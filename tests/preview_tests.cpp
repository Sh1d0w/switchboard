#include "switchboard_tests.h"

// QML may fetch only the daemon's blobs (agent markdown embeds images).
void SwitchboardTests::networkGuardAllowsOnlyBlobs() {
    GuardedNetworkAccessManager g(QUrl("http://127.0.0.1:7777"));
    const QString sha(64, 'a');
    QVERIFY(g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/" + sha)));
    QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/projects")));
    QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/../projects")));
    QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/%2e%2e/projects")));
    QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/x?y=1")));
    QVERIFY(!g.allowed(QUrl("http://evil.example/api/v1/blobs/" + sha)));
    QVERIFY(!g.allowed(QUrl("http://u@127.0.0.1:7777/api/v1/blobs/" + sha)));
    // what it fetches says the app's API level, as every other request does
    ReleaseHost host;
    host.handle = [](const ReleaseHost::Req &) { return ReleaseHost::Resp{200, "png", {}, -1}; };
    GuardedNetworkAccessManager h(QUrl(host.url()));
    QNetworkReply *r = h.get(QNetworkRequest(QUrl(host.url() + "/api/v1/blobs/" + sha)));
    QSignalSpy done(r, &QNetworkReply::finished);
    QTRY_COMPARE(done.count(), 1);
    QCOMPARE(host.log.size(), 1);
    QCOMPARE(host.log.first().headers.value("switchboard-client-api"), QByteArray::number(Backend::clientApi));
    r->deleteLater();
}

void SwitchboardTests::previewSandboxMediaOnlyForPrPages() {
    PreviewSandbox sb;
    const QString media = "/api/v1/projects/pj/pulls/app/7/media?u=https%3A%2F%2Fgithub.com%2Fuser-attachments%2Fassets%2Fa1";
    const QString other = "/api/v1/projects/pj/pulls/app/7/media?u=https%3A%2F%2Fgithub.com%2Fuser-attachments%2Fassets%2Fb2";
    QVERIFY(!sb.prPageLinks(media));
    sb.page("<p><img src=\"" + other + "\"></p>", "html"); // (an artifact naming it doesn't count)
    QVERIFY(!sb.prPageLinks(other));
    sb.page("<p><img src=\"" + media + "\" alt=\"x\"></p>", "pr");
    QVERIFY(sb.prPageLinks(media));
    QVERIFY(!sb.prPageLinks(other));
    QVERIFY(!sb.prPageLinks(media.left(media.size() - 1))); // (a prefix of a linked URL doesn't count)
}

// A request's media streams to WebEngine as it arrives, at the file's own positions: the
// part a Range asked for, a skip when the host sent it from 0, a cut transfer failing.
void SwitchboardTests::mediaStreamPositions() {
    QObject owner;
    auto *part = new MediaStream(4, 10, &owner);
    QVERIFY(!part->isSequential());
    QCOMPARE(part->size(), 10);
    QVERIFY(part->seek(4));
    char buf[16];
    QCOMPARE(part->read(buf, 16), 0); // (nothing yet: wait for readyRead)
    part->append("456");
    part->append("789");
    part->finish(true);
    QCOMPARE(part->read(buf, 16), 6);
    QCOMPARE(QByteArray(buf, 6), QByteArray("456789"));
    QVERIFY(part->atEnd());

    auto *whole = new MediaStream(0, 10, &owner); // (asked from 6, the host sent all of it)
    QVERIFY(whole->seek(6));
    QVERIFY(!whole->seek(-1));
    whole->append("0123");
    QCOMPARE(whole->read(buf, 16), 0);
    whole->append("456789");
    QCOMPARE(whole->read(buf, 16), 4);
    QCOMPARE(QByteArray(buf, 4), QByteArray("6789"));
    QVERIFY(whole->atEnd());

    auto *cut = new MediaStream(0, 10, &owner);
    cut->append("01");
    cut->finish(false);
    QCOMPARE(cut->read(buf, 16), 2);
    QCOMPARE(cut->read(buf, 16), -1);
    QVERIFY(!cut->atEnd());

    auto *unsized = new MediaStream(0, 0, &owner);
    QVERIFY(unsized->isSequential());
    unsized->append("ab");
    QVERIFY(!unsized->atEnd());
    unsized->finish(true);
    QCOMPARE(unsized->read(buf, 16), 2);
    QCOMPARE(unsized->read(buf, 16), -1);
    QVERIFY(unsized->atEnd());
}

// fetchMedia sends the page's Range and hands over the stream once the headers are in.
void SwitchboardTests::fetchMediaStreamsTheRange() {
    MockGitHost host;
    host.custom = [&host](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!r.path.endsWith("/media"))
            return false;
        status = 206;
        body = "456789";
        host.headers = "Content-Range: bytes 4-9/10\r\n";
        return true;
    };
    Backend backend(host.url());
    QObject job;
    int status = -1;
    QPointer<MediaStream> got;
    backend.fetchMedia("/api/v1/projects/pj/pulls/app/7/media?u=x", "bytes=4-", &job, [&](int s, const QByteArray &, MediaStream *b) { status = s; got = b; });
    QTRY_COMPARE(status, 206);
    QVERIFY(got);
    QCOMPARE(host.log.last().headers.value("Range"), QString("bytes=4-"));
    QCOMPARE(got->size(), 10);
    QVERIFY(got->seek(4));
    QByteArray all;
    QTRY_VERIFY((all += got->readAll(), all.size() == 6));
    QCOMPARE(all, QByteArray("456789"));
    QTRY_VERIFY(got->atEnd());

    host.custom = [](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!r.path.endsWith("/media"))
            return false;
        status = 403, body = "{\"error\":\"not one of the attachment URLs\"}";
        return true;
    };
    status = -1;
    got = nullptr;
    bool called = false;
    backend.fetchMedia("/api/v1/projects/pj/pulls/app/7/media?u=y", {}, &job, [&](int s, const QByteArray &, MediaStream *b) { called = true; status = s; got = b; });
    QTRY_VERIFY(called);
    QCOMPARE(status, 403);
    QVERIFY(!got);

    // a part that isn't where the page asked (an unknown total, a later start) is refused
    for (const char *cr : {"Content-Range: bytes 4-9/*\r\n", "Content-Range: bytes 4-9/10\r\n"}) {
        host.custom = [&host, cr](const MockGitHost::Req &r, int &status, QByteArray &body) {
            if (!r.path.endsWith("/media"))
                return false;
            status = 206, body = "456789", host.headers = cr;
            return true;
        };
        called = false;
        backend.fetchMedia("/api/v1/projects/pj/pulls/app/7/media?u=z", "bytes=2-", &job, [&](int s, const QByteArray &, MediaStream *b) { called = true; status = s; got = b; });
        QTRY_VERIFY(called);
        QVERIFY2(status == 502 && !got, cr);
    }

    // a host that ignored the Range: the stream skips to where the page asked
    host.custom = [&host](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!r.path.endsWith("/media"))
            return false;
        status = 200, body = "0123456789", host.headers = {};
        return true;
    };
    got = nullptr;
    backend.fetchMedia("/api/v1/projects/pj/pulls/app/7/media?u=w", "bytes=4-", &job, [&](int s, const QByteArray &, MediaStream *b) { status = s; got = b; });
    QTRY_VERIFY(got);
    QCOMPARE(status, 200);
    QVERIFY(got->seek(4));
    all.clear();
    QTRY_VERIFY((all += got->readAll(), all.size() >= 6 || got->atEnd()));
    QCOMPARE(all, QByteArray("456789"));
}

// A slow reader gets a large body whole and in order, with at most a few MB held.
void SwitchboardTests::fetchMediaHoldsBackForASlowReader() {
    QByteArray big(9 << 20, Qt::Uninitialized);
    for (int i = 0; i < big.size(); ++i)
        big[i] = char(i * 7 + i / 4096);
    MockGitHost host;
    host.custom = [&big](const MockGitHost::Req &r, int &status, QByteArray &body) {
        if (!r.path.endsWith("/media"))
            return false;
        status = 200, body = big;
        return true;
    };
    Backend backend(host.url());
    QObject job;
    QPointer<MediaStream> got;
    backend.fetchMedia("/api/v1/projects/pj/pulls/app/7/media?u=x", {}, &job, [&](int, const QByteArray &, MediaStream *b) { got = b; });
    QTRY_VERIFY(got);
    QByteArray all;
    char chunk[256 << 10];
    qint64 most = 0;
    QElapsedTimer t;
    t.start();
    while (all.size() < big.size() && t.elapsed() < 30000) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        most = qMax(most, got->buffered());
        const qint64 n = got->read(chunk, sizeof chunk);
        if (n < 0)
            break;
        all.append(chunk, int(n));
    }
    QCOMPARE(all.size(), big.size());
    QVERIFY(all == big);
    QVERIFY2(most <= 4 * MediaStream::kLow, QByteArray::number(most));
    QTRY_VERIFY(got->atEnd());
}

void SwitchboardTests::previewSandboxAllowsOnlyItsOwnPages() {
    QVERIFY(PreviewSandbox::allowed(QUrl("sbpreview://page/0b6c2d1e")));
    QVERIFY(PreviewSandbox::allowed(QUrl("sbpreview://page/mermaid.min.js")));
    QVERIFY(PreviewSandbox::allowed(QUrl("data:image/png;base64,AAAA")));
    QVERIFY(!PreviewSandbox::allowed(QUrl("sbpreview://other/x")));
    QVERIFY(!PreviewSandbox::allowed(QUrl("qrc:/Main.qml")));
    QVERIFY(!PreviewSandbox::allowed(QUrl("https://example.com/x.png")));
    QVERIFY(!PreviewSandbox::allowed(QUrl("http://127.0.0.1:7777/api/v1/projects")));
    QVERIFY(!PreviewSandbox::allowed(QUrl("file:///etc/passwd")));
    QVERIFY(!PreviewSandbox::allowed(QUrl("blob:sbpreview://page/x")));
    // the policy each page gets: nothing remote, no forms, no frames; only diagrams load a script
    const QByteArray html = PreviewSandbox::csp("html"), diagram = PreviewSandbox::csp("mermaid");
    QVERIFY(html.startsWith("default-src 'none'") && html.contains("form-action 'none'") && !html.contains("'self'"));
    QVERIFY(diagram.contains("script-src 'self'") && !diagram.contains("unsafe-eval"));
    // no eval on either kind (as on Android), and nothing a page could connect to or start
    for (const QByteArray &p : {html, diagram}) {
        QVERIFY(!p.contains("unsafe-eval"));
        for (const char *d : {"connect-src 'none'", "worker-src 'none'", "child-src 'none'", "object-src 'none'", "img-src data:"})
            QVERIFY2(p.contains(d), d);
    }
}

// A page opts in to the app's theme with <meta name="switchboard-theme"> in its head;
// the tag in a script, a comment or the body doesn't count.
void SwitchboardTests::previewThemeIsOptIn() {
    for (const char *yes : {"<meta name=\"switchboard-theme\" content=\"app\"><p>x",
                            "<!doctype html><html><head><META NAME='switchboard-theme' CONTENT='app'></head><body>x",
                            "<head><meta charset=utf-8><meta name=switchboard-theme content=app>",
                            "<meta content=\"app\" name=\"switchboard-theme\"/>"})
        QVERIFY2(PreviewSandbox::optsIn(yes), yes);
    for (const char *no : {"<p>plain</p>",
                           "<head></head><body><meta name=\"switchboard-theme\" content=\"app\">",
                           "<head><script>const t='<meta name=\"switchboard-theme\">'</script></head>",
                           "<!-- <meta name=\"switchboard-theme\" content=\"app\"> --><p>x",
                           "<body><pre>&lt;meta name=\"switchboard-theme\"&gt;</pre><meta name=\"switchboard-theme\">",
                           "<meta name=\"switchboard-themes\" content=\"app\">",
                           "<meta property=\"og:title\" content=\"switchboard-theme\">"})
        QVERIFY2(!PreviewSandbox::optsIn(no), no);
}

// The theme a page gets: every variable of the contract (the same names on Android and in
// the html-artifact skill), the colour scheme, and nothing that could leave the rule.
void SwitchboardTests::previewThemeVariables() {
    QCOMPARE(PreviewSandbox::themeVars(),
             QStringList({"bg", "surface", "surface-2", "line", "text", "strong", "muted", "accent", "on-accent",
                          "accent-soft", "ok", "warn", "bad", "info", "magenta", "blue", "orange", "radius", "font",
                          "mono", "font-size"}));
    Theme theme(QDir::tempPath() + "/sb-no-theme"); // Tokyo Night defaults
    const QVariantMap t = PreviewSandbox::themeTokens(&theme);
    QVERIFY(t.value("dark").toBool());
    const QString css = PreviewSandbox::themeCss(t);
    QVERIFY2(css.startsWith(":root{color-scheme:dark;--sb-bg:#1a1b26;--sb-surface:#24283b;"), qPrintable(css));
    for (const QString &v : PreviewSandbox::themeVars())
        QVERIFY2(css.contains(";--sb-" + v + ":"), qPrintable(v));
    QVERIFY(css.contains("--sb-accent-soft:rgba(")); // translucent colours as rgba(), not #aarrggbb
    QVERIFY(css.endsWith("}") && css.count('{') == 1 && css.count('}') == 1);
    // a hostile value can't close the rule or the style element
    QVariantMap bad = t;
    bad["font"] = "x}</style><script>alert(1)</script>{";
    bad["dark"] = false;
    const QString page = PreviewSandbox::themed("<p>hi</p>", bad);
    QVERIFY(!page.contains("<script"));
    QVERIFY(page.startsWith("<!doctype html><html data-sb-theme=\"light\"><head><meta charset=\"utf-8\"><style id=\"sb-theme\">:root{color-scheme:light;"));
    QVERIFY(page.endsWith("</style><p>hi</p>"));
    // the live update: one script, the values as JSON
    const QString js = PreviewSandbox::themeScript(t);
    QVERIFY(js.contains("getElementById('sb-theme')") && js.contains("new Event('sb-theme')") && js.contains("\"mode\":\"dark\""));
}

// The sandbox for real (WebEngine, offscreen): an opted-in page gets the variables and the
// theme's background, eval and WebGL are off, and a theme change reaches the running page
// without reloading it. A page that doesn't opt in stays as it was, on white.
void SwitchboardTests::previewThemedPageFollowsTheTheme() {
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    auto writePalette = [&](const QString &look) {
        QFile colors(themeDir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly | QIODevice::Truncate));
        colors.write(paletteToml(look));
    };
    writePalette("dark");
    Theme theme(themeDir.path());
    PreviewSandbox preview;
    QmlHarness h(560, 640);
    h.view.rootContext()->setContextProperty("theme", &theme);
    h.view.rootContext()->setContextProperty("preview", &preview);
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; property var result; property bool done\n"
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
    const QString demo = QString::fromUtf8(themedDemoPage());
    QVERIFY(PreviewSandbox::optsIn(demo));
    // covered in the page's background from the start until the page has drawn: with both
    // fallback timers out of reach, only the page's own "drawn" line can lift the cover
    sv->setProperty("settleMs", 600000);
    sv->setProperty("longestMs", 600000);
    sv->setProperty("source", demo);
    QVERIFY(sv->property("covered").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(js("window.__ready === true").toBool(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    sv->setProperty("settleMs", 700);
    sv->setProperty("longestMs", 3500);
    QCOMPARE(js("window.__themeEvents").toInt(), 0); // baked in: nothing pushed on load
    QCOMPARE(sv->property("backgroundColor").value<QColor>(), QColor("#1a1b26"));
    const QString bgVar = "getComputedStyle(document.documentElement).getPropertyValue('--sb-bg').trim()";
    QCOMPARE(js(bgVar).toString(), QString("#1a1b26"));
    QCOMPARE(js("getComputedStyle(document.body).backgroundColor").toString(), QString("rgb(26, 27, 38)"));
    QCOMPARE(js("document.documentElement.getAttribute('data-sb-theme')").toString(), QString("dark"));
    QCOMPARE(js("document.documentElement.getAttribute('lang')").toString(), QString("en")); // the page's own <html> merged
    QCOMPARE(js("window.__evalResult").toString(), QString("blocked"));
    QCOMPARE(js("window.__webgl").toString(), QString("none"));
    QCOMPARE(js("window.__storage").toString(), QString("blocked"));
    h.shot("html-artifact-themed-dark");

    // the theme changes: the running page follows, without a reload
    QVERIFY(js("window.__x = 42; true").toBool());
    QSignalSpy changed(&theme, &Theme::changed);
    writePalette("light");
    QTRY_VERIFY_WITH_TIMEOUT(changed.count() > 0, 5000);
    QTRY_COMPARE_WITH_TIMEOUT(js(bgVar).toString(), QString("#eff1f5"), 5000);
    QCOMPARE(js("window.__x").toInt(), 42);
    QCOMPARE(js("document.documentElement.getAttribute('data-sb-theme')").toString(), QString("light"));
    QVERIFY(js("window.__themeEvents").toInt() >= 1); // (the file may be read half-written first)
    QCOMPARE(js("getComputedStyle(document.documentElement).getPropertyValue('--sb-accent').trim()").toString(), QString("#1e66f5"));
    QCOMPARE(sv->property("backgroundColor").value<QColor>(), QColor("#eff1f5"));
    if (!qEnvironmentVariableIsEmpty("SB_SHOTS"))
        QTest::qWait(300); // (the canvas redraws in the new colours)
    h.shot("html-artifact-themed-light");

    // a page that doesn't opt in: no variables, white behind it, and a theme change leaves it alone
    sv->setProperty("source", QString("<!doctype html><title>t</title><style>body{font:15px sans-serif;margin:24px}</style>"
                                      "<h2>Plain page</h2><p>No theme tag: shown as written, on white.</p>"
                                      "<script>window.__ready2=true</script>"));
    QTRY_VERIFY_WITH_TIMEOUT(js("window.__ready2 === true").toBool(), 20000);
    QCOMPARE(js(bgVar).toString(), QString());
    QVERIFY(js("document.getElementById('sb-theme') === null").toBool());
    QCOMPARE(sv->property("backgroundColor").value<QColor>(), QColor("white"));
    h.shot("html-artifact-unthemed");

    // a page's link is offered only on a click: its script's own navigation and window.open aren't
    QSignalSpy offered(sv, SIGNAL(linkRequested(QString)));
    QVERIFY(js("document.body.insertAdjacentHTML('afterbegin', '<a id=\"go\" href=\"https://example.com/clicked\" "
               "style=\"position:fixed;left:0;top:0;width:200px;height:200px;display:block\">go</a>'); true").toBool());
    QVERIFY(js("location.href = 'https://example.com/script'; window.open('https://example.com/popup'); true").toBool());
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(100, 100));
    QTRY_VERIFY_WITH_TIMEOUT(offered.count() > 0, 5000);
    QCOMPARE(offered.count(), 1);
    QCOMPARE(offered.at(0).at(0).toString(), QString("https://example.com/clicked"));

    // a theme change that comes as a new page starts loading (the old one still shown, with
    // no theme in it) reaches the new page once it has loaded: it isn't spent on the old one
    const QUrl before = sv->property("pageUrl").toUrl();
    sv->setProperty("source", QString("<!doctype html><meta name=\"switchboard-theme\" content=\"app\">"
                                      "<p>next</p><script>window.__themeEvents=0;window.__ready3=true;"
                                      "addEventListener('sb-theme',function(){window.__themeEvents++})</script>"));
    QTRY_VERIFY(sv->property("pageUrl").toUrl() != before); // (its reload has run: the new page is loading)
    sv->setProperty("pushedTheme", QString("stale")); // as if the theme had changed since it was built
    QMetaObject::invokeMethod(sv, "pushTheme");       // the change arrives at once
    QTRY_VERIFY_WITH_TIMEOUT(js("window.__ready3 === true").toBool(), 20000);
    QTRY_COMPARE_WITH_TIMEOUT(js("window.__themeEvents").toInt(), 1, 5000);
    QCOMPARE(sv->property("pushedTheme").toString(), PreviewSandbox::themeScript(&theme));

    // The window stops drawing (hidden, another workspace): the view is hidden with it, and
    // when the window draws again it comes back, covered until the page has drawn: its old
    // frame is gone by then (it showed black). The page itself is the same one, still running.
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    QVERIFY(js("window.__x = 7; true").toBool());
    QSignalSpy stopped(&h.view, &QQuickWindow::sceneGraphAboutToStop);
    h.view.hide();
    QTRY_VERIFY(stopped.count() > 0);
    QTRY_VERIFY(sv->property("parked").toBool());
    QVERIFY(!qobject_cast<QQuickItem *>(sv)->isVisible());
    QVERIFY(sv->property("covered").toBool());
    h.view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&h.view));
    QTRY_VERIFY(!sv->property("parked").toBool());
    QVERIFY(qobject_cast<QQuickItem *>(sv)->isVisible());
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    QCOMPARE(js("window.__x").toInt(), 7);

    // The view is shown again only behind the cover (recorded the moment it shows), and a
    // page that had the keyboard has it again.
    auto *item = qobject_cast<QQuickItem *>(sv);
    QList<bool> coveredWhenShown;
    QObject::connect(item, &QQuickItem::visibleChanged, item, [&] {
        if (item->isVisible())
            coveredWhenShown << sv->property("covered").toBool();
    });
    item->forceActiveFocus();
    QTRY_VERIFY(item->hasActiveFocus());
    // A new page loads while the window doesn't draw, and the page's fallback timer runs out
    // meanwhile: nothing is uncovered while hidden (it came back black).
    sv->setProperty("settleMs", 100);
    h.view.hide();
    QTRY_VERIFY(sv->property("parked").toBool());
    sv->setProperty("source", QString("<!doctype html><p>loaded while hidden</p><script>window.__hidden=true</script>"));
    QTRY_VERIFY_WITH_TIMEOUT(js("window.__hidden === true").toBool(), 20000);
    QTest::qWait(400); // (past settleMs)
    QVERIFY(sv->property("covered").toBool());
    h.view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&h.view));
    QTRY_VERIFY(!sv->property("parked").toBool());
    QCOMPARE(coveredWhenShown, QList<bool>({true})); // (covered the moment it showed)
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    QTRY_VERIFY(item->hasActiveFocus());
    sv->setProperty("settleMs", 700);

    // A stop while the window still draws (an output off and on, occlusion): the page is
    // back on the next frame, and stays: no loop of hiding and showing.
    coveredWhenShown.clear();
    QMetaObject::invokeMethod(&h.view, "sceneGraphAboutToStop");
    QVERIFY(sv->property("parked").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("parked").toBool(), 1500);
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    QTest::qWait(1500);
    QVERIFY(!sv->property("parked").toBool() && item->isVisible());
    QCOMPARE(coveredWhenShown, QList<bool>({true}));
    QVERIFY(item->hasActiveFocus());

    // A page busy in a long script before its first frame: the view still shows the page
    // before it, so it stays covered past the longest cover, until it has drawn.
    sv->setProperty("longestMs", 500);
    sv->setProperty("source", QString("<!doctype html><body style=\"background:#123\"><p>busy</p>"
                                      "<script>var t=Date.now();while(Date.now()-t<2500){}</script>"));
    QTRY_VERIFY(sv->property("covered").toBool());
    QTest::qWait(1200); // (past the longest cover, well before the script ends)
    QVERIFY(sv->property("covered").toBool());
    QVERIFY(sv->property("loading").toBool());
    { // (not a silent blank: the cover says so, with Reload)
        auto *slow = h.view.rootObject()->findChild<QQuickItem *>("sandboxStopped");
        QVERIFY(slow && slow->isVisible());
        QVERIFY(h.texts(slow).contains("The page is still loading."));
        QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 8000);
        QVERIFY(!slow->isVisible());
    }
    QVERIFY(js("document.querySelector('p').textContent").toString() == "busy");
    // A load that doesn't end on a page that has drawn (covered again, nothing more comes):
    // the longest cover shows what it drew.
    sv->setProperty("longestMs", 1000);
    QMetaObject::invokeMethod(sv, "coverUp");
    QVERIFY(sv->property("covered").toBool());
    QTest::qWait(500);
    QVERIFY(sv->property("covered").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 2000);

    // The page's renderer dies: the page's background with a reload, never black; Reload
    // brings the page back.
    QTRY_VERIFY(sv->property("renderProcessPid").toLongLong() > 0);
    ::kill(pid_t(sv->property("renderProcessPid").toLongLong()), SIGKILL);
    QTRY_VERIFY_WITH_TIMEOUT(sv->property("stopped").toBool(), 10000);
    QVERIFY(sv->property("covered").toBool());
    QTest::qWait(1500); // (past the longest cover, 1 s here, and settleMs: it stays, with the reload)
    QVERIFY(sv->property("covered").toBool());
    sv->setProperty("longestMs", 3500);
    auto *note = h.view.rootObject()->findChild<QQuickItem *>("sandboxStopped");
    QVERIFY(note && note->isVisible());
    auto *reloadButton = h.view.rootObject()->findChild<QQuickItem *>("sandboxReload");
    QVERIFY(reloadButton);
    QMetaObject::invokeMethod(reloadButton, "clicked");
    QVERIFY(!sv->property("stopped").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 15000);
    QVERIFY(!note->isVisible());

    // Typing in a page's field, the window leaves and comes back (the window loses its
    // activation first, as on a workspace switch): the keys go to the field again.
    sv->setProperty("source", QString("<!doctype html><input id=i><script>window.__ready4=true</script>"));
    QTRY_VERIFY_WITH_TIMEOUT(js("window.__ready4 === true").toBool(), 20000);
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    item->forceActiveFocus();
    QVERIFY(js("document.getElementById('i').focus(); document.activeElement.id").toString() == "i");
    QTest::keyClick(&h.view, Qt::Key_A); QTest::keyClick(&h.view, Qt::Key_B);
    QTRY_COMPARE_WITH_TIMEOUT(js("document.getElementById('i').value").toString(), QString("ab"), 5000);
    QWindow other; // (another window takes the activation, then this one stops drawing)
    other.resize(100, 100);
    other.show();
    other.requestActivate();
    QTRY_VERIFY(!h.view.isActive());
    h.view.hide();
    QTRY_VERIFY(sv->property("parked").toBool());
    h.view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&h.view));
    h.view.requestActivate();
    QTRY_VERIFY(!sv->property("parked").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 5000);
    QTest::keyClick(&h.view, Qt::Key_C); QTest::keyClick(&h.view, Qt::Key_D);
    QTRY_COMPARE_WITH_TIMEOUT(js("document.getElementById('i').value").toString(), QString("abcd"), 5000);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}
