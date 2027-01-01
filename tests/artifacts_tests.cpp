#include "switchboard_tests.h"

// The artifact fixture's document: the export plan in its real shape (record kinds, one
// event line, filters, manifest, rollout). Marketing screenshots show this too, so it has
// to read as a document a person wrote — and stay tall enough for the scroll assertions
// in artifactPanelScrollsDeletesAndExpands.
QString SwitchboardTests::artifactDocBody() {
    return QString(
        "# Export chats and traces\n\n"
        "The export writes each chat as one JSON Lines file and a manifest beside it. Nothing leaves "
        "the server you run: the zip is written wherever the server writes its database.\n\n"
        "## What each line holds\n\n"
        "| Record | Holds | Notes |\n|---|---|---|\n"
        "| `chat` | id, project_id, parent_id, kind, title | one per chat |\n"
        "| `event` | the turn's messages and tool calls, in order | `payload_raw` when the payload is large |\n"
        "| `usage` | tokens and cost per model call | summed into the manifest |\n\n"
        "## One event line\n\n"
        "```json\n{\"id\": 17, \"type\": \"event\", \"payload\": {\"role\": \"agent\", \"text\": \"Opened pull request #40\"}}\n```\n\n"
        "```go\nfunc export(project, model string, from, to time.Time) (io.Reader, error)\n```\n\n"
        "## Field reference\n\n"
        "| Field | Type | Notes |\n|---|---|---|\n"
        "| `id` | int | stable per record within its file |\n"
        "| `type` | string | `chat`, `event` or `usage` |\n"
        "| `project_id` | string | the project the chat belongs to |\n"
        "| `parent_id` | string | empty for a root chat |\n"
        "| `kind` | string | coordinator, agent or helper |\n"
        "| `title` | string | the chat's title at export time |\n"
        "| `model` | string | provider/model of the call |\n"
        "| `tokens_in` | int | prompt tokens billed |\n"
        "| `tokens_out` | int | completion tokens billed |\n"
        "| `cost` | float | USD at the provider's rate |\n"
        "| `events_path` | string | where the events file sits in the zip |\n"
        "| `manifest_version` | int | 2 for this format |\n\n"
        "## Filters\n\n"
        "- a date range, per chat or per project\n"
        "- a model, across every provider you configured\n"
        "- a project, archived ones included\n\n"
        "## The manifest\n\n"
        "Manifest v2 carries the counts the zip holds, so a restore can check itself before it reads a line.\n\n"
        "## Why JSON Lines\n\n"
        "One record per line means a restore can stream: read, check, move on, without holding the zip in "
        "memory. A corrupted line fails loudly at its own byte offset, not at the end of the file.\n\n"
        "## Rollout\n\n"
        "1. Export pane in Settings, with the filters above\n"
        "2. A dry run that writes the manifest and prints what it would zip\n"
        "3. Restore check: read the manifest, verify the counts, then stop\n\n"
        "## Restore check\n\n"
        "1. Read the manifest and add up the per-chat counts\n"
        "2. Stream each events file, verifying one record per line\n"
        "3. Compare token totals against the usage records\n"
        "4. Stop before writing anything: the check is read-only\n\n"
        "## Out of scope\n\n"
        "- attachment bytes (a follow-up can add them per chat)\n"
        "- timing beyond what the server already measures\n"
        "- rewriting history: an export never edits an earlier one\n\n"
        "## Field notes\n\n"
        "- secrets are masked on the way out, the same pass the trace export uses\n"
        "- a chat's events keep their order across compaction: the raw tail is never rewritten\n"
        "- re-exporting a chat appends a manifest version, it never edits the old one\n\n"
        "The plan is deliberately boring: a format a restore can stream, counts a person can add up, "
        "and nothing that needs a service to read.\n");
}

// The artifact panel (the large view's content): a long one scrolls by the wheel with its
// scroll bar in sight; the expand button is gone (the click that opens an artifact opens the
// large view itself); the shared close button dismisses the view; the delete button asks once
// more, then deletes it on the server and closes it.
void SwitchboardTests::artifactPanelScrollsDeletesAndCloses() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "POST" && r.path == "/projects/pj/artifacts/delete") {
            out = R"({"deleted":1})";
            return true;
        }
        return false;
    };
    Theme theme;
    Markdown md(&theme);
    Backend backend(host.url());
    backend.m_projectId = "pj";
    QString body = artifactDocBody();
    backend.m_artifact = QVariantMap{{"id", "ar_0123456789"}, {"title", "Plan: export chats"}, {"kind", "plan"}, {"version", 2}, {"latest", 2}, {"author", "t0123456789"}, {"content", body}};
    QQuickView view;
    QStringList warnings;
    QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
        for (const auto &w : ws)
            warnings << w.toString();
    });
    backend.setEngine(view.engine());
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    QQmlComponent c(view.engine());
    c.setData("import QtQuick\nRectangle { width: 1280; height: 760; color: Qt.rgba(0,0,0,0.6); property int dismisses: 0\n"
              " ArtifactPanel { objectName: \"big\"; x: 40; y: 40; width: 820; height: parent.height - 80; onDismissRequested: parent.dismisses++ } }",
              QUrl("qrc:/artifacttest.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl(), &c, root);
    view.resize(1280, 760);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *big = root->findChild<QQuickItem *>("big");
    QVERIFY(big);
    auto named = [](QQuickItem *in, const QString &name) { const auto l = itemsNamed(in, name); return l.isEmpty() ? nullptr : l.first(); };
    auto click = [&](QQuickItem *item) {
        QTest::qWait(80); // (the layout settles: a button that just showed has moved things)
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseMove(&view, at);
        QTest::mouseClick(&view, Qt::LeftButton, {}, at);
    };

    // no expand button: the large view is the only place an artifact shows
    QVERIFY(itemsNamed(big, "artifactExpand").isEmpty());

    // scrolls, with its bar showing
    QQuickItem *read = named(big, "artifactRead");
    QVERIFY(read);
    QVERIFY(read->width() > 700); // (the readable column, not the narrow panel's)
    auto *flick = qvariant_cast<QQuickItem *>(read->property("contentItem"));
    QTRY_VERIFY(flick->property("contentHeight").toReal() > read->height());
    QQuickItem *bar = nullptr; // the vertical scroll bar: always on while there's more
    std::function<void(QQuickItem *)> findBar = [&](QQuickItem *i) {
        for (QQuickItem *k : i->childItems()) {
            if (k->inherits("QQuickScrollBar") && k->property("orientation").toInt() == Qt::Vertical)
                bar = k;
            findBar(k);
        }
    };
    findBar(read);
    QVERIFY(bar);
    QCOMPARE(bar->property("policy").toInt(), 2); // ScrollBar.AlwaysOn
    // narrower, the text wraps to more lines: its end can still be reached
    QQuickItem *shown = named(big, "artifactReadText");
    QVERIFY(shown);
    const qreal wide = shown->height();
    big->setWidth(500);
    QTRY_VERIFY(shown->height() > wide);
    QTRY_COMPARE(flick->property("contentHeight").toReal(), shown->height());
    big->setWidth(820);
    QTRY_COMPARE(shown->height(), wide);
    QTRY_COMPARE(flick->property("contentHeight").toReal(), wide);
    const QPoint at = read->mapToScene(QPointF(read->width() / 2, read->height() / 2)).toPoint();
    QTest::mouseMove(&view, at);
    for (int i = 0; i < 4; ++i) {
        QWheelEvent wheel(at, view.mapToGlobal(at), QPoint(), QPoint(0, -120), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QGuiApplication::sendEvent(&view, &wheel);
    }
    QTRY_VERIFY(flick->property("contentY").toReal() > 50);
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        view.grabWindow().save(dir + "/artifact-large.png");
    }

    // the shared close button: its wash and icon parts, and it dismisses the view
    QQuickItem *close = named(big, "artifactClose");
    QVERIFY(close);
    QVERIFY(close->isVisible());
    QVERIFY(!itemsNamed(close, "artifactCloseWash").isEmpty());
    QVERIFY(!itemsNamed(close, "artifactCloseIcon").isEmpty());
    click(close);
    QCOMPARE(root->property("dismisses").toInt(), 1);

    // an edit can be left without saving: the text goes back to the version shown
    big->setProperty("editing", true);
    QQuickItem *discard = named(big, "artifactDiscard");
    QTRY_VERIFY(discard->isVisible());
    QVERIFY(!close->isVisible()); // (the close button waits while an edit is open)
    click(discard);
    QTRY_VERIFY(!big->property("editing").toBool());
    QCOMPARE(host.changes().size(), 0); // (nothing saved)

    // delete: the first click asks, the second deletes on the server and closes it
    QQuickItem *del = named(big, "artifactDelete");
    QVERIFY(del && del->isVisible());
    click(del);
    QQuickItem *confirm = named(big, "artifactDeleteConfirm");
    QTRY_VERIFY(confirm->isVisible());
    QCOMPARE(host.count("POST", "/projects/pj/artifacts/delete"), 0);
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(300);
        view.grabWindow().save(dir + "/artifact-delete-armed.png");
    }
    QTest::qWait(600); // (a double click doesn't count as the second)
    click(confirm);
    QTRY_COMPARE(host.count("POST", "/projects/pj/artifacts/delete"), 1);
    QCOMPARE(host.log.last().body.value("ids").toArray().first().toString(), QString("ar_0123456789"));
    QTRY_VERIFY(!backend.artifact().contains("id"));
    QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
}

// The large artifact view: it opens over the window with the artifact, Esc takes it back at
// once (no click into it first) and takes the artifact with it, its close button does the
// same, an unsaved edit keeps it open, and closing the artifact closes it.
// A plan the server sends a page for shows that page in the sandbox (sections, tables,
// flows), its markdown a click away; a plan without one (an older server) renders natively.
void SwitchboardTests::artifactPanelShowsAPlanPage() {
    MockGitHost host;
    Theme theme;
    Markdown md(&theme);
    Backend backend(host.url());
    backend.m_projectId = "pj";
    const QString page = "<!doctype html><html><head><meta name=\"switchboard-theme\" content=\"app\"><title>Plan</title></head><body><h1>Export chats</h1></body></html>";
    backend.m_artifact = QVariantMap{{"id", "ar_0123456789"}, {"title", "Plan: export chats"}, {"kind", "plan"}, {"version", 1}, {"latest", 1},
                                     {"author", "t0123456789"}, {"content", "# Export chats\n\n## Summary\n\nBody.\n"}, {"page", page}};
    PreviewSandbox preview;
    QQuickView view; // (after preview: it goes first)
    backend.setEngine(view.engine());
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    QQmlComponent c(view.engine());
    c.setData("import QtQuick\nRectangle { width: 1000; height: 700; ArtifactPanel { objectName: \"big\"; anchors.fill: parent } }", QUrl("qrc:/plantest.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl(), &c, root);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *big = root->findChild<QQuickItem *>("big");
    QVERIFY(big);
    QVERIFY(big->property("planPage").toBool());
    auto *loader = itemsNamed(big, "artifactPage").value(0);
    QVERIFY(loader);
    QTRY_VERIFY(loader->property("active").toBool());
    QTRY_VERIFY(qvariant_cast<QQuickItem *>(loader->property("item")));
    auto *sv = qvariant_cast<QQuickItem *>(loader->property("item"));
    QCOMPARE(sv->property("kind").toString(), QString("html"));
    QCOMPARE(sv->property("source").toString(), page);
    QVERIFY(sv->property("themedPage").toBool());
    // the markdown is the source a click away
    big->setProperty("showSource", true);
    QTRY_VERIFY(!loader->property("active").toBool());
    // no page (an older server): the plan renders natively, as before
    big->setProperty("showSource", false);
    QVariantMap old = backend.m_artifact;
    old.remove("page");
    backend.m_artifact = old;
    emit backend.artifactChanged();
    QTRY_VERIFY(!big->property("planPage").toBool());
    QTRY_VERIFY(!loader->property("active").toBool());
    QVERIFY(itemsNamed(big, "artifactRead").value(0)->isVisible());
}

// An answer in a plan's page goes to the server as numbers, with the version shown and the chat
// that made the plan; the answered plan then replaces it. A refusal says why and shows the newest.
void SwitchboardTests::planAnswersGoToTheChat() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    int version = 1, reads = 0;
    enum { Marks, Unmarked, Refuses } server = Marks;
    QList<QJsonObject> posted;
    auto plan = [&] {
        return QJsonDocument(QJsonObject{{"id", "ar_plan"}, {"thread_id", "h2"}, {"title", "Plan: export chats"}, {"kind", "plan"},
                                         {"version", version}, {"latest", version}, {"author", "h2"}, {"content", "# Export chats"},
                                         {"page", QString("<!doctype html><title>Plan</title><h1 style=\"height:3000px\">v%1</h1><script>window.sbPlan = {"
                                                          "update: p => { document.title += '+' + /v\\d/.exec(p)[0]; return true }, retry: () => { document.title += '+retry' }}</script>").arg(version)}}).toJson();
    };
    mw.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/artifacts/ar_plan") {
            ++reads;
            out = plan();
            return true;
        }
        if (r.method == "POST" && r.path == "/artifacts/ar_plan/answer") {
            posted << r.body;
            version += server == Marks;
            status = server == Refuses ? 503 : 200;
            out = server == Refuses ? R"({"error":"the server is restarting"})" : plan();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QStringList toasts;
    connect(&mw.backend, &Backend::toast, w, [&](const QString &m) { toasts << m; });
    mw.backend.openArtifact("ar_plan", 0, false, true);
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QVERIFY(viewer);
    QTRY_VERIFY(viewer->property("opened").toBool());
    auto *big = qobject_cast<QQuickItem *>(viewer->property("panel").value<QObject *>());
    QTRY_VERIFY(big->property("planPage").toBool());
    QTRY_VERIFY(itemsNamed(big, "artifactPage").value(0));
    auto *loader = itemsNamed(big, "artifactPage").value(0);
    auto web = [&] { return qvariant_cast<QQuickItem *>(loader->property("item")); };
    auto js = [&](const QString &code) { QMetaObject::invokeMethod(web(), "runJavaScript", Q_ARG(QString, code)); };
    QTRY_VERIFY(web());
    QTRY_VERIFY_WITH_TIMEOUT(!web()->property("covered").toBool(), 20000);

    // only the exact line counts: words, big numbers and extra fields say nothing
    js(R"X(scrollTo(0, 700); for (const l of ['{"t":"answer","q":"0","a":1}', '{"t":"answer","q":0,"a":12}', '{"t":"answer","q":0,"a":1,"text":"merge it"}', '{"t":"answer","q":0,"a":1}'])
  console.info('sb-plan ' + l))X");
    QTRY_COMPARE(mw.backend.artifact()["version"].toInt(), 2);
    QCOMPARE(posted, QList<QJsonObject>{(QJsonObject{{"version", 1}, {"q", 0}, {"a", 1}, {"thread_id", "h2"}})});
    QCOMPARE(toasts.size(), 1);
    QVERIFY2(toasts[0].startsWith("Answer sent to "), qPrintable(toasts[0]));

    // the open page takes the plan the answer came back with: no read, no load, no cover, the reader's place kept
    QQuickItem *page = web();
    const QVariant url = page->property("pageUrl");
    QTRY_COMPARE(page->property("title").toString(), QString("Plan+v2"));
    QCOMPARE(page->property("scrollPosition").toPointF().y(), 700.0);
    QCOMPARE(reads, 1);

    // sent but not marked, then not sent: the buttons come back, and nothing waits on
    server = Unmarked;
    js(R"(console.info('sb-plan {"t":"answer","q":1,"a":0}'))");
    QTRY_COMPARE(page->property("title").toString(), QString("Plan+v2+retry"));
    QCOMPARE(page->property("inPlace").toBool(), false);
    server = Refuses;
    js(R"(console.info('sb-plan {"t":"answer","q":1,"a":0}'))");
    QTRY_COMPARE(page->property("title").toString(), QString("Plan+v2+retry+retry"));
    QCOMPARE(posted.size(), 3);
    QCOMPARE(posted[2]["version"].toInt(), 2);
    QCOMPARE(toasts.value(2), QString("Not sent: the server is restarting"));
    QCOMPARE(web(), page);
    QCOMPARE(page->property("pageUrl"), url);
    QVERIFY(!page->property("covered").toBool());
}

// An artifact's download name: its title, safe on any file system, with the format's
// extension; code keeps the extension its title has.
void SwitchboardTests::artifactFileNames() {
    QCOMPARE(Backend::artifactFileName("Checkout redesign", "html"), QString("Checkout redesign.html"));
    QCOMPARE(Backend::artifactFileName("Plan: export / import <v2>?", "md"), QString("Plan export import v2.md"));
    QCOMPARE(Backend::artifactFileName("../../etc/passwd", "md"), QString("etc passwd.md"));
    QCOMPARE(Backend::artifactFileName("  ..hidden.  ", "md"), QString("hidden.md"));
    QCOMPARE(Backend::artifactFileName("notes.md", "md"), QString("notes.md"));      // (not notes.md.md)
    QCOMPARE(Backend::artifactFileName("Report .html", "html"), QString("Report.html")); // (no "Report .html")
    QCOMPARE(Backend::artifactFileName("", "svg"), QString("artifact.svg"));
    QCOMPARE(Backend::artifactFileName("tab\there\nnewline", "md"), QString("tab here newline.md"));
    // odd spaces are spaces (no-break, em, ideographic, zero-width, BOM)
    QCOMPARE(Backend::artifactFileName(QString::fromUtf8("a b c　d​e﻿f"), "md"), QString("a b c d e f.md"));
    // code: its own extension when it is source or text, else text
    QCOMPARE(Backend::artifactFileName("seed.py", ""), QString("seed.py"));
    QCOMPARE(Backend::artifactFileName("Fix for v1.2", ""), QString("Fix for v1.2.txt")); // (".2" is no type)
    QCOMPARE(Backend::artifactFileName("evil.html", ""), QString("evil.html.txt"));
    QCOMPARE(Backend::artifactFileName("setup.exe", ""), QString("setup.exe.txt"));
    QCOMPARE(Backend::artifactFileName("Main.KT", ""), QString("Main.KT"));
    // an older version: the number before the extension
    QCOMPARE(Backend::artifactFileName("seed.py", "", 2), QString("seed v2.py"));
    QCOMPARE(Backend::artifactFileName("Meeting notes", "md", 3), QString("Meeting notes v3.md"));
    // Windows' device names
    // one part of a long title: shortened, the part (and a version) still in the name
    QCOMPARE(Backend::artifactFileName(Backend::partTitle("Shop", "A3 Cart: total"), "png"), QString("Shop - A3 Cart total.png"));
    QCOMPARE(Backend::artifactFileName(Backend::partTitle(QString(300, 'x'), "A3 Cart"), "png", 12), QString(180, 'x') + " - A3 Cart v12.png");
    QCOMPARE(Backend::artifactFileName("CON", "md"), QString("CON_.md"));
    QCOMPARE(Backend::artifactFileName("nul", "txt"), QString("nul_.txt"));
    QCOMPARE(Backend::artifactFileName("com1.txt", ""), QString("com1_.txt"));
    QCOMPARE(Backend::artifactFileName("CON", "md", 2), QString("CON v2.md"));
    // at most 200 bytes of UTF-8 before the extension, cut between characters, the version kept
    QCOMPARE(Backend::artifactFileName(QString(300, 'x'), "html"), QString(200, 'x') + ".html");
    QCOMPARE(Backend::artifactFileName(QString(300, 'x'), "md", 12), QString(196, 'x') + " v12.md");
    QString faces;
    for (int i = 0; i < 120; ++i)
        faces += QString::fromUtf8("\xF0\x9F\x98\x80"); // (4 bytes, a surrogate pair)
    const QString cut = Backend::artifactFileName(faces, "md");
    QCOMPARE(cut.toUtf8().size(), 200 + 3);
    QCOMPARE(QString::fromUtf8(cut.toUtf8()), cut); // (no half pair)
    QCOMPARE(Backend::artifactFileName(QString(150, QChar(0xe9)), "md").size(), 100 + 3); // (é: 2 bytes)
}

// A downloaded HTML artifact keeps the sandbox's policy, first in the page (after a doctype).
void SwitchboardTests::artifactHtmlExportKeepsThePolicy() {
    const QString csp = QString::fromLatin1(PreviewSandbox::csp("html"));
    const QString meta = "<meta charset=\"utf-8\"><meta http-equiv=\"Content-Security-Policy\" content=\"" + csp + "\">";
    QCOMPARE(PreviewSandbox::exportPage("<!doctype html><html><p>x"), "<!doctype html>" + meta + "<html><p>x");
    QCOMPARE(PreviewSandbox::exportPage("<!-- made by an agent -->\n<!DOCTYPE html>\n<p>x"),
             "<!-- made by an agent -->\n<!DOCTYPE html>" + meta + "\n<p>x");
    QCOMPARE(PreviewSandbox::exportPage("<p>no doctype</p><script>x()</script>"), meta + "<p>no doctype</p><script>x()</script>");
    QVERIFY(csp.contains("connect-src 'none'") && csp.contains("script-src 'unsafe-inline'"));
}

// An HTML artifact's link is offered (the bar under the page) only when the user clicks it:
// the page's own script navigating, at load or later, raises nothing.
void SwitchboardTests::artifactPanelOffersOnlyClickedLinks() {
    PreviewSandbox preview;
    QmlHarness h(900, 560);
    Markdown md(&h.theme);
    h.view.rootContext()->setContextProperty("markdown", &md);
    h.view.rootContext()->setContextProperty("preview", &preview);
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ArtifactPanel { objectName: \"big\"; anchors.fill: parent } }"),
             qPrintable(h.warnings.join("\n")));
    auto *big = h.find("big");
    QVERIFY(big);
    const QString page = "<!doctype html><html><body style=\"margin:0;padding:24px;font:16px sans-serif;background:#f6f3ec;color:#1b2a22\">"
                         "<h1 style=\"margin:0 0 8px\">Fernwood field guide</h1><p style=\"margin:0\">Trails, maps and the autumn opening times.</p>"
                         "<a href=\"https://example.com/fernwood-guide\" style=\"position:fixed;left:24px;top:120px;width:240px;height:48px;"
                         "line-height:48px;text-align:center;background:#2d6a4f;color:#fff;border-radius:6px;text-decoration:none\">Read the full guide</a>"
                         "<script>setTimeout(function () { location.href = 'https://example.com/redirect' }, 300)</script>"
                         "</body></html>";
    h.backend.m_artifact = QVariantMap{{"id", "ar_guide"}, {"kind", "html"}, {"title", "Fernwood field guide"},
                                       {"content", page}, {"version", 1}, {"latest", 1}};
    emit h.backend.artifactChanged();
    auto *loader = big->findChild<QQuickItem *>("artifactPage");
    QVERIFY(loader);
    QTRY_VERIFY_WITH_TIMEOUT(loader->property("item").value<QQuickItem *>(), 5000);
    auto *sv = loader->property("item").value<QQuickItem *>();
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool() && !sv->property("loading").toBool(), 15000);
    QTest::qWait(1000); // (the page's own redirect has fired by now: a negative check)
    QCOMPARE(big->property("pendingLink").toString(), QString());
    h.shot("artifact-link-not-offered");
    const QPoint at = sv->mapToScene(QPointF(24 + 120, 120 + 24)).toPoint();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTRY_COMPARE_WITH_TIMEOUT(big->property("pendingLink").toString(), QString("https://example.com/fernwood-guide"), 5000);
    QTest::qWait(300);
    h.shot("artifact-link-offered");
}

// Download, each kind: HTML and a design canvas as the page (with the sandbox's policy), a
// plan as its page or its Markdown, Markdown as is, code with its own extension, a diagram as
// a standalone picture or its Mermaid source; an older version shown is the one saved, named
// so. The menu's formats save straight to the Downloads folder under a new name; Save as…
// asks, with the file type's extension for a name typed without one.
void SwitchboardTests::artifactDownloadsEachKind() {
    MockGitHost host;
    Theme theme;
    Markdown md(&theme);
    Backend backend(host.url());
    backend.m_projectId = "pj";
    QTemporaryDir dir, downloads;
    backend.m_downloadDir = downloads.path(); // (never the real Downloads)
    PreviewSandbox preview;
    QQuickView view;
    backend.setEngine(view.engine());
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.rootContext()->setContextProperty("markdown", &md);
    view.rootContext()->setContextProperty("preview", &preview);
    QQmlComponent c(view.engine());
    c.setData("import QtQuick\nRectangle { width: 1000; height: 700; ArtifactPanel { objectName: \"big\"; anchors.fill: parent } }", QUrl("qrc:/dltest.qml"));
    QObject *root = c.create(view.rootContext());
    QVERIFY2(root, qPrintable(c.errorString()));
    view.setContent(QUrl(), &c, root);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    auto *big = root->findChild<QQuickItem *>("big");
    QVERIFY(big);
    auto *toast = big->findChild<QObject *>("artifactToast");
    QVERIFY(toast);
    QFile canvasFile(QString(FIXTURES "/server-canvas.html"));
    QVERIFY(canvasFile.open(QIODevice::ReadOnly));
    const QString canvas = QString::fromUtf8(canvasFile.readAll());
    const QString planPage = "<!doctype html><html><head><title>Plan</title></head><body><h1>Export chats</h1></body></html>";
    auto open = [&](const QVariantMap &a) {
        QVariantMap m = a;
        m.insert("id", "ar_" + a.value("kind").toString());
        if (!m.contains("version")) {
            m.insert("version", 1);
            m.insert("latest", 1);
        }
        backend.m_artifact = m;
        emit backend.artifactChanged();
    };
    auto formats = [&]() {
        QVariant r;
        QMetaObject::invokeMethod(big, "downloadFormats", Q_RETURN_ARG(QVariant, r));
        QStringList exts;
        for (const QVariant &f : r.toList())
            exts << f.toMap().value("ext").toString();
        return exts;
    };
    auto name = [&](const QString &ext) {
        QVariant r;
        QMetaObject::invokeMethod(big, "downloadName", Q_RETURN_ARG(QVariant, r), Q_ARG(QVariant, ext));
        return r.toString();
    };
    auto save = [&](const QString &file, int index) {
        const QString url = QUrl::fromLocalFile(dir.filePath(file)).toString();
        QMetaObject::invokeMethod(big, "saveAs", Q_ARG(QVariant, url), Q_ARG(QVariant, index));
    };
    auto download = [&](int index) { QMetaObject::invokeMethod(big, "downloadAs", Q_ARG(QVariant, index)); };
    auto readIn = [&](const QString &folder, const QString &file) {
        QFile f(QDir(folder).filePath(file));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString("(missing)");
    };
    auto read = [&](const QString &file) { return readIn(dir.path(), file); };
    auto got = [&](const QString &file) { return readIn(downloads.path(), file); };

    // HTML (a design canvas): the page, with the sandbox's policy first; the menu's download
    // goes to Downloads, a second one beside it, and the toast offers the folder
    open({{"kind", "html"}, {"title", "Fernwood: autumn storefront"}, {"content", canvas}});
    QCOMPARE(formats(), QStringList({"html"}));
    QCOMPARE(name("html"), QString("Fernwood autumn storefront.html"));
    save("canvas.html", 0);
    QCOMPARE(read("canvas.html"), PreviewSandbox::exportPage(canvas));
    QVERIFY(read("canvas.html").indexOf("Content-Security-Policy") < read("canvas.html").indexOf("<script"));
    download(0);
    QCOMPARE(got("Fernwood autumn storefront.html"), PreviewSandbox::exportPage(canvas));
    QCOMPARE(toast->property("actionText").toString(), QString("Show in folder"));
    QVERIFY(toast->property("message").toString().startsWith("Saved Fernwood autumn storefront.html"));
    download(0);
    QCOMPARE(got("Fernwood autumn storefront (2).html"), PreviewSandbox::exportPage(canvas));

    // the menu lists the formats, then Save as…
    QMetaObject::invokeMethod(big, "openDownloadMenu");
    auto *menu = big->findChild<QObject *>("artifactDownloadMenu");
    QVERIFY(menu);
    QTRY_VERIFY(menu->property("opened").toBool());
    auto *menuItem = qvariant_cast<QQuickItem *>(menu->property("contentItem")); // (in the window's overlay)
    QCOMPARE(itemsNamed(menuItem, "downloadFormat").size(), 1);
    QCOMPARE(itemsNamed(menuItem, "downloadSaveAs").size(), 1);
    pointerLightsRows(&view, menu);
    // while a header button's menu is open the button has no tooltip (it sat on the menu's
    // first item); it has it again once the menu is closed
    auto *downloadButton = itemsNamed(big, "artifactDownload").value(0);
    QVERIFY(downloadButton);
    QCOMPARE(downloadButton->property("tip").toString(), QString());
    QMetaObject::invokeMethod(menu, "close");
    QTRY_COMPARE(downloadButton->property("tip").toString(), QString("Download"));
    // ESC closes the menu itself (it holds the focus, focus: true) and leaves the panel open
    QMetaObject::invokeMethod(big, "openDownloadMenu");
    QTRY_VERIFY(menu->property("opened").toBool());
    pressEscapeOnPopup(&view, menu);
    QTRY_VERIFY(!menu->property("visible").toBool());
    QVERIFY(big->property("visible").toBool());
    {
        const QVariant wasCanvas = big->property("canvas"), wasImage = big->property("canvasImage");
        big->setProperty("canvas", true); // (as the page's ready line sets them: can: image)
        big->setProperty("canvasImage", true);
        auto *imageButton = itemsNamed(big, "canvasCopyImage").value(0);
        QVERIFY(imageButton);
        QTRY_VERIFY(imageButton->isVisible());
        QCOMPARE(imageButton->property("tip").toString(), QString("Copy or save as an image or PDF"));
        QMetaObject::invokeMethod(big, "openImageMenu");
        auto *imageMenu = big->findChild<QObject *>("canvasImageMenu");
        QVERIFY(imageMenu);
        QTRY_VERIFY(imageMenu->property("opened").toBool());
        QCOMPARE(imageButton->property("tip").toString(), QString());
        pointerLightsRows(&view, imageMenu);
        QMetaObject::invokeMethod(imageMenu, "close");
        QTRY_COMPARE(imageButton->property("tip").toString(), QString("Copy or save as an image or PDF"));
        QMetaObject::invokeMethod(big, "openImageMenu"); // (and ESC closes it, not the view under it)
        QTRY_VERIFY(imageMenu->property("opened").toBool());
        pressEscapeOnPopup(&view, imageMenu);
        QTRY_VERIFY(!imageMenu->property("visible").toBool());
        big->setProperty("canvas", wasCanvas);
        big->setProperty("canvasImage", wasImage);
    }

    open({{"kind", "plan"}, {"title", "Checkout redesign"}, {"content", "# Plan\n\n## Summary\n\nBody.\n"}, {"page", planPage}});
    QCOMPARE(formats(), QStringList({"html", "md"}));
    save("plan.html", 0);
    QCOMPARE(read("plan.html"), planPage);
    save("plan-source", 1); // (no extension typed: the format's)
    QCOMPARE(read("plan-source.md"), QString("# Plan\n\n## Summary\n\nBody.\n"));
    save("typed.md", 0); // (an extension typed: that format)
    QCOMPARE(read("typed.md"), QString("# Plan\n\n## Summary\n\nBody.\n"));
    save("odd.final", 0); // (an extension this artifact doesn't save as: the format's added)
    QCOMPARE(read("odd.final.html"), planPage);
    // the name the dialog confirmed is the only one replaced: odd.final.html, already there,
    // is kept, and the save takes a new name beside it
    QFile(dir.filePath("odd.final.html")).open(QIODevice::WriteOnly | QIODevice::Truncate);
    save("odd.final", 0);
    QCOMPARE(read("odd.final.html"), QString());
    QCOMPARE(read("odd.final (2).html"), planPage);
    download(1);
    QCOMPARE(got("Checkout redesign.md"), QString("# Plan\n\n## Summary\n\nBody.\n"));

    open({{"kind", "markdown"}, {"title", "Meeting notes"}, {"content", "# Notes\n"}, {"version", 2}, {"latest", 3}});
    QCOMPARE(formats(), QStringList({"md"}));
    QCOMPARE(name("md"), QString("Meeting notes v2.md")); // (an older version: named so)
    save("notes.md", 0);
    QCOMPARE(read("notes.md"), QString("# Notes\n"));
    // the dialog saves what it was opened for: a newer version (or another artifact) shown
    // by the time it is accepted is not saved under the name picked for the old one
    auto *dialog = big->findChild<QObject *>("artifactSaveDialog");
    QVERIFY(dialog);
    auto accept = [&](const QString &file) {
        dialog->setProperty("selectedFile", QUrl::fromLocalFile(dir.filePath(file)));
        QMetaObject::invokeMethod(dialog, "accepted");
    };
    dialog->setProperty("taken", "ar_markdown@2");
    accept("accepted.md");
    QCOMPARE(read("accepted.md"), QString("# Notes\n"));
    open({{"kind", "markdown"}, {"title", "Meeting notes"}, {"content", "# Notes, v3\n"}, {"version", 3}, {"latest", 3}});
    accept("stale.md");
    QCOMPARE(read("stale.md"), QString("(missing)"));

    open({{"kind", "code"}, {"title", "seed.py"}, {"content", "print('hi')\n"}, {"version", 1}, {"latest", 2}});
    QCOMPARE(formats(), QStringList({"py"}));
    QCOMPARE(name("py"), QString("seed v1.py"));

    // Save as… proposes the name, whole (a "#" in a title is part of the name, not the URL's
    // fragment), and a name typed without an extension gets the file type's. Opened only
    // where no desktop dialog can answer (offscreen, no portal): never on a real desktop.
    open({{"kind", "html"}, {"title", "Q3 #1 report?"}, {"content", "<p>q3</p>"}});
    const QString bus = qEnvironmentVariable("DBUS_SESSION_BUS_ADDRESS");
    const bool isolated = QGuiApplication::platformName() == "offscreen" && qEnvironmentVariableIsEmpty("QT_QPA_PLATFORMTHEME")
                          && qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY") && !bus.isEmpty() && !bus.contains("/run/user");
    if (isolated) {
        QMetaObject::invokeMethod(big, "saveAsDialog");
        QCOMPARE(QUrl(dialog->property("selectedFile").toString()).fileName(), QString("Q3 #1 report.html"));
        QCOMPARE(dialog->property("defaultSuffix").toString(), QString("html"));
        QMetaObject::invokeMethod(dialog, "close");
    } else {
        qWarning("Save as… dialog not opened: the test isn't isolated from the desktop (QT_QPA_PLATFORMTHEME, session bus)");
    }

    // a diagram: a standalone picture (text labels, no HTML inside; its size; a background
    // rectangle), or its source
    open({{"kind", "mermaid"}, {"title", "Checkout flow"}, {"content", "flowchart LR\n  Cart --> Pay"}});
    auto *loader = itemsNamed(big, "artifactPage").value(0);
    QVERIFY(loader);
    QTRY_VERIFY(qvariant_cast<QQuickItem *>(loader->property("item")));
    QCOMPARE(formats(), QStringList({"svg", "mmd"}));
    save("flow.mmd", 1);
    QCOMPARE(read("flow.mmd"), QString("flowchart LR\n  Cart --> Pay"));
    auto *sv = qvariant_cast<QQuickItem *>(loader->property("item"));
    QTRY_VERIFY_WITH_TIMEOUT(!sv->property("covered").toBool(), 20000);
    download(0);
    QTRY_VERIFY_WITH_TIMEOUT(got("Checkout flow.svg").contains("Cart"), 20000);
    const QString svg = got("Checkout flow.svg");
    { // the page loaded again meanwhile (as on a theme change): drawn in the new page
        QFile::remove(QDir(downloads.path()).filePath("Checkout flow (2).svg"));
        download(0);
        QMetaObject::invokeMethod(sv, "reload");
        QTRY_VERIFY2_WITH_TIMEOUT(got("Checkout flow (2).svg").contains("Cart"), qPrintable(toast->property("message").toString()), 20000);
    }
    QVERIFY2(svg.startsWith("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<svg"), qPrintable(svg.left(200)));
    QVERIFY(svg.contains("xmlns=\"http://www.w3.org/2000/svg\""));
    QVERIFY2(!svg.contains("foreignObject"), qPrintable(svg.left(400)));
    QVERIFY(svg.contains("<text xml:space=\"preserve\"") || svg.contains(" xml:space=\"preserve\""));
    QVERIFY2(QRegularExpression("<svg[^>]* width=\"[0-9.]+\"").match(svg).hasMatch(), qPrintable(svg.left(400)));
    QVERIFY2(QRegularExpression("<svg[^>]*><rect [^>]*fill=\"rgb\\(").match(svg).hasMatch(), qPrintable(svg.left(400)));
    QVERIFY(svg.trimmed().endsWith("</svg>"));
    // the other kinds of diagram too: no HTML inside any of them
    for (const char *src : {"classDiagram\n  class Cart {\n    +items int\n  }\n  Cart --> Order : makes",
                            "stateDiagram-v2\n  [*] --> Open\n  Open --> Paid : pay now\n  Paid --> [*]",
                            "sequenceDiagram\n  Shopper->>Shop: pay now\n  Shop-->>Shopper: receipt sent",
                            "erDiagram\n  CART ||--o{ ITEM : holds"}) {
        open({{"kind", "mermaid"}, {"title", "Kind"}, {"content", QString::fromUtf8(src)}});
        auto *v = qvariant_cast<QQuickItem *>(itemsNamed(big, "artifactPage").value(0)->property("item"));
        QTRY_VERIFY_WITH_TIMEOUT(v && !v->property("covered").toBool() && !v->property("loading").toBool(), 20000);
        QFile::remove(QDir(downloads.path()).filePath("Kind.svg"));
        download(0);
        QTRY_VERIFY2_WITH_TIMEOUT(got("Kind.svg").contains("</svg>"), qPrintable(QString(src) + " | " + toast->property("message").toString()), 20000);
        const QString k = got("Kind.svg");
        QVERIFY2(!k.contains("foreignObject"), src);
        QVERIFY2(QRegularExpression("<svg[^>]*><rect [^>]*fill=\"rgb\\(").match(k).hasMatch(), src);
    }
    open({{"kind", "mermaid"}, {"title", "Checkout flow"}, {"content", "flowchart LR\n  Cart --> Pay"}});
    QTRY_VERIFY(qvariant_cast<QQuickItem *>(loader->property("item")));
    // the source shown instead: only the source to save, and the picture asked for anyway
    // says why not
    big->setProperty("showSource", true);
    QTRY_VERIFY(!loader->property("active").toBool());
    QCOMPARE(formats(), QStringList({"mmd"}));
    save("flow.svg", 0); // (typed .svg: the source as flow.svg.mmd, never source named .svg)
    QCOMPARE(read("flow.svg.mmd"), QString("flowchart LR\n  Cart --> Pay"));
    save("flow.svg", 0); // (again: beside it, not over it)
    QCOMPARE(read("flow.svg (2).mmd"), QString("flowchart LR\n  Cart --> Pay"));
    QMetaObject::invokeMethod(big, "exportSvg", Q_ARG(QVariant, QVariant::fromValue(view.engine()->evaluate("(function(){})"))));
    QVERIFY(toast->property("message").toString().contains("isn't drawn"));
    // the button is there whenever the artifact is read, not mid-edit
    auto *button = itemsNamed(big, "artifactDownload").value(0);
    QVERIFY(button && button->isVisible());
    QMetaObject::invokeMethod(big, "toggleEdit");
    QVERIFY(!button->isVisible());
}

void SwitchboardTests::artifactViewerOpensAndEscCloses() {
    QmlHarness h(1280, 800);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    QString body = artifactDocBody();
    const QVariantMap art{{"id", "ar_0123456789"}, {"title", "Plan: export chats"}, {"kind", "plan"}, {"version", 1}, {"latest", 1}, {"author", "user"}, {"content", body}};
    h.backend.m_artifact = art;
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg\n ArtifactViewer { objectName: \"viewer\" } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *viewer = h.find("viewer");
    QQuickWindow *w = &h.view;
    QVERIFY(viewer);
    auto reopen = [&] { // (the artifact is open again for the next check: the bindings follow)
        h.backend.m_artifact = art;
        QMetaObject::invokeMethod(&h.backend, "artifactChanged");
        QMetaObject::invokeMethod(viewer, "open");
        QTRY_VERIFY(viewer->property("opened").toBool());
    };
    QMetaObject::invokeMethod(viewer, "open");
    QTRY_VERIFY(viewer->property("opened").toBool());
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        w->grabWindow().save(dir + "/artifact-viewer.png");
    }
    pressEscapeOnPopup(w, viewer);
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(!h.backend.artifact().contains("id")); // (the view is where an artifact shows: closing it closes the artifact)

    // an unsaved edit keeps it open
    reopen();
    QObject *panel = viewer->findChild<QObject *>("bigArtifact");
    QVERIFY(panel);
    panel->setProperty("editing", true);
    pressEscapeOnPopup(w, viewer);
    QTest::qWait(300);
    QVERIFY(viewer->property("visible").toBool());
    panel->setProperty("editing", false);

    // its close button (the shared CloseButton): the view closes and so does the artifact
    auto *big = qobject_cast<QQuickItem *>(panel);
    const auto closes = itemsNamed(big, "artifactClose");
    QVERIFY(!closes.isEmpty());
    h.click(closes.first());
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(!h.backend.artifact().contains("id"));

    // the artifact closes (deleted, or closed elsewhere): the view stays, on the list
    h.backend.m_artifacts = {art, QVariantMap{{"id", "ar_9876543210"}, {"title", "Notes"}, {"kind", "markdown"}, {"version", 2}, {"latest", 2}}};
    emit h.backend.artifactsChanged();
    reopen();
    QTRY_COMPARE(itemsNamed(qobject_cast<QQuickItem *>(viewer->property("contentItem").value<QObject *>()), "artifactRow").size(), 2);
    h.backend.closeArtifact();
    QTest::qWait(200);
    QVERIFY(viewer->property("visible").toBool());
    QVERIFY(!panel->property("visible").toBool());
    { // nothing open: the list takes the whole width, with the view's close button
        auto *content = qobject_cast<QQuickItem *>(viewer->property("contentItem").value<QObject *>());
        QQuickItem *list = itemsNamed(content, "artifactList").value(0);
        QTRY_VERIFY(list->width() > viewer->property("width").toReal() - 2);
        QCOMPARE(viewer->property("width").toReal(), 960.0); // (as the other lists; an open artifact takes the window)
        QVERIFY(itemsNamed(content, "artifactViewerClose").value(0)->isVisible());
    }
    // another row while an edit is unsaved: not switched, and the user is told
    reopen();
    panel->setProperty("editing", true);
    QMetaObject::invokeMethod(viewer, "pick", Q_ARG(QVariant, "ar_9876543210"));
    QCOMPARE(h.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    panel->setProperty("editing", false);
    // full window: the list makes room
    viewer->setProperty("fullWindow", true);
    QTRY_VERIFY(!itemsNamed(qobject_cast<QQuickItem *>(viewer->property("contentItem").value<QObject *>()), "artifactList").value(0)->isVisible());
    viewer->setProperty("fullWindow", false);
    pressEscapeOnPopup(w, viewer);
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The large view's full-window toggle (the design canvas gets the room of a canvas): the
// viewer fills the overlay, Esc still closes it, and reopening starts in the large view.
void SwitchboardTests::artifactViewerFullWindowToggle() {
    QmlHarness h(1280, 800);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    h.view.rootContext()->setContextProperty("markdown", md);
    const QVariantMap art{{"id", "ar_0123456789"}, {"title", "Landing page — three directions"}, {"kind", "plan"}, {"version", 1}, {"latest", 1}, {"author", "agent"}, {"content", "# Canvas\n\nThree artboards, one page.\n"}};
    h.backend.m_artifact = art;
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg\n ArtifactViewer { objectName: \"viewer\" } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *viewerObj = h.find("viewer");
    QQuickWindow *w = &h.view;
    QVERIFY(viewerObj);
    QMetaObject::invokeMethod(viewerObj, "open");
    QTRY_VERIFY(viewerObj->property("opened").toBool());
    const int largeW = viewerObj->property("width").toInt();
    QVERIFY(largeW < 1280); // (the large view keeps its margins)
    auto *big = qobject_cast<QQuickItem *>(viewerObj->findChild<QObject *>("bigArtifact"));
    QVERIFY(big);
    auto named = [](QQuickItem *in, const QString &name) { const auto l = itemsNamed(in, name); return l.isEmpty() ? nullptr : l.first(); };
    QQuickItem *toggle = named(big, "artifactFullWindow");
    QVERIFY(toggle && toggle->isVisible());
    h.click(toggle);
    QTRY_VERIFY(viewerObj->property("fullWindow").toBool());
    QCOMPARE(viewerObj->property("width").toInt(), 1280);
    QCOMPARE(viewerObj->property("height").toInt(), 800);
    if (const QString dir = qEnvironmentVariable("SB_SHOTS"); !dir.isEmpty()) {
        QTest::qWait(400);
        w->grabWindow().save(dir + "/artifact-full-window.png");
    }
    // Esc closes the full-window view (and the artifact with it); reopening starts in the
    // large view again
    pressEscapeOnPopup(w, viewerObj);
    QTRY_VERIFY(!viewerObj->property("visible").toBool());
    QVERIFY(!h.backend.artifact().contains("id"));
    h.backend.m_artifact = art;
    QMetaObject::invokeMethod(&h.backend, "artifactChanged");
    QMetaObject::invokeMethod(viewerObj, "open");
    QTRY_VERIFY(viewerObj->property("opened").toBool());
    QVERIFY(!viewerObj->property("fullWindow").toBool());
    QCOMPARE(viewerObj->property("width").toInt(), largeW);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The artifacts browser's header close: present and wired, and the click closes it.
void SwitchboardTests::artifactsBrowserCloseButtonCloses() {
    QmlHarness h(2400, 1500);
    QVERIFY2(h.load("import QtQuick\nItem { width: 2400; height: 1500; ArtifactsBrowser { objectName: \"ab\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *ab = h.find("ab");
    QVERIFY(ab);
    QMetaObject::invokeMethod(ab, "open");
    QTRY_VERIFY(ab->property("opened").toBool());
    QList<QQuickItem *> closeBtns = itemsNamed(h.view.contentItem(), "artifactsClose");
    QVERIFY(!closeBtns.isEmpty());
    QVERIFY(!itemsNamed(closeBtns.first(), "artifactsCloseWash").isEmpty());
    QVERIFY(!itemsNamed(closeBtns.first(), "artifactsCloseIcon").isEmpty());
    h.click(closeBtns.first());
    QTRY_VERIFY_WITH_TIMEOUT(!ab->property("opened").toBool(), 2000);
    QStringList bad;
    for (const QString &w : h.warnings)
        if (!w.contains("Connection refused")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// Whose artifacts a chat lists, and that an agent's own are asked of the server by chat:
// the project's list holds only its newest 1000, so one of the chat's older ones would be
// missing from it. The coordinator's and the main chat list the project's.
void SwitchboardTests::chatArtifactsAreAskedOfTheServerByChat() {
    bool knowsChat = true;
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method != "GET" || r.path != "/projects/pj/artifacts")
            return false;
        auto art = [](const char *id, const char *thread) { return QJsonObject{{"id", id}, {"title", id}, {"kind", "markdown"}, {"version", 1}, {"thread_id", thread}}; };
        if (knowsChat && r.query.contains("chat=h1")) {
            host.headers = "X-Total-Count: 2\r\n";
            out = QJsonDocument(QJsonArray{art("old1", "h1"), art("old2", "h1")}).toJson();
        } else if (knowsChat && r.query.contains("chat=")) {
            host.headers = "X-Total-Count: 0\r\n";
            out = "[]";
        } else { // the project's newest (of 1500), none of them h1's; also what a server without ?chat= answers
            host.headers = "X-Total-Count: 1500\r\n";
            out = QJsonDocument(QJsonArray{art("new1", "main"), art("new2", "h2"), art("new3", "h1x")}).toJson();
        }
        return true;
    };
    Backend b(host.url());
    b.m_projectId = "pj";
    auto chat = [&](const char *id, const char *parent, const char *kind, qint64 created) {
        b.m_threads.insert(id, QVariantMap{{"id", id}, {"project_id", "pj"}, {"parent_id", parent}, {"kind", kind}, {"created", created}});
    };
    chat("main", "", "orchestrator", 1);
    chat("lead2", "", "orchestrator", 5); // a second coordinator
    chat("plain", "", "chat", 6);         // another top-level chat: its own
    chat("h1", "main", "sub", 7);
    chat("c1", "plain", "consult", 8);
    QCOMPARE(b.artifactScopeOf(b.m_threads["main"].toMap()), QString());
    QCOMPARE(b.artifactScopeOf(b.m_threads["lead2"].toMap()), QString());
    QCOMPARE(b.artifactScopeOf(b.m_threads["plain"].toMap()), QString("plain"));
    QCOMPARE(b.artifactScopeOf(b.m_threads["h1"].toMap()), QString("h1"));
    QCOMPARE(b.artifactScopeOf(b.m_threads["c1"].toMap()), QString("c1"));
    QCOMPARE(b.artifactScopeOf({}), QString());
    // (a project whose main chat is a plain chat: the main one still lists the project's)
    b.m_threads.insert("solo", QVariantMap{{"id", "solo"}, {"project_id", "pj9"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"created", 1}});
    QCOMPARE(b.artifactScopeOf(b.m_threads["solo"].toMap()), QString());

    b.loadArtifacts();
    QTRY_COMPARE(b.artifacts().size(), 3);
    QCOMPARE(b.artifactsTotal(), 1500); // (the server's count, not the page's)
    QSignalSpy changed(&b, &Backend::chatArtifactsChanged);
    b.m_threadId = "h1";
    emit b.threadSelected();
    QCOMPARE(b.artifactScope(), QString("h1"));
    QTRY_COMPARE(b.chatArtifacts().size(), 2);
    QCOMPARE(b.chatArtifacts().value(0).toMap().value("id").toString(), QString("old1")); // not in the project's list at all
    QCOMPARE(b.chatArtifactsTotal(), 2);
    {
        int byChat = 0;
        for (const auto &r : std::as_const(host.log))
            byChat += r.path == "/projects/pj/artifacts" && r.query.contains("chat=h1") && r.query.contains("limit=1000");
        QCOMPARE(byChat, 1);
    }
    // the chats' records arriving again ask nothing more; an artifact event does
    const int asked = host.log.size();
    emit b.threadsChanged();
    emit b.threadsChanged();
    QTest::qWait(60);
    QCOMPARE(host.log.size(), asked);
    b.handleEvent({{"type", "artifact"}, {"project_id", "pj"}, {"thread_id", "h1"}, {"payload", QVariantMap{{"id", "old1"}}}});
    QTRY_VERIFY(host.log.size() >= asked + 2); // (the project's and the chat's)
    // the coordinator's: the project's, and the agent's list is gone at once
    b.m_threadId = "main";
    emit b.threadSelected();
    QCOMPARE(b.artifactScope(), QString());
    QCOMPARE(b.chatArtifacts().size(), 0);
    // an answer for the chat that was open is dropped when another opened meanwhile
    host.getDelayMs = 200;
    b.m_threadId = "h1";
    emit b.threadSelected();
    QTest::qWait(40);
    host.getDelayMs = 0;
    b.m_threadId = "plain";
    emit b.threadSelected();
    QTest::qWait(400);
    QCOMPARE(b.artifactScope(), QString("plain"));
    QCOMPARE(b.chatArtifacts().size(), 0);
    QCOMPARE(b.chatArtifactsTotal(), 0);
    // a server that doesn't know ?chat= answers the project's: only this chat's are kept
    knowsChat = false;
    b.m_threadId = "h1";
    emit b.threadSelected();
    QTest::qWait(200);
    QCOMPARE(b.chatArtifacts().size(), 0);
    b.m_threadId = "h2";
    b.m_threads.insert("h2", QVariantMap{{"id", "h2"}, {"project_id", "pj"}, {"parent_id", "main"}, {"kind", "sub"}, {"created", 9}});
    emit b.threadSelected();
    QTRY_COMPARE(b.chatArtifacts().size(), 1);
    QCOMPARE(b.chatArtifactsTotal(), 1); // (not the project's 1500)
    QVERIFY(changed.count() > 0);
}

// A page's text sits in the hidden source view and editor only while they show: a ~600 KB
// design canvas kept in them froze the window for seconds each time it opened (Qt lays out
// and draws a hidden TextArea's text).
void SwitchboardTests::artifactTextOnlyWhileShown() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    QFile canvasFile(QString(FIXTURES "/server-canvas.html"));
    QVERIFY(canvasFile.open(QIODevice::ReadOnly));
    const QString canvas = QString::fromUtf8(canvasFile.readAll());
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/artifacts/ar_canvas") {
            out = QJsonDocument(QJsonObject{{"id", "ar_canvas"}, {"thread_id", "h2"}, {"title", "Canvas"}, {"kind", "html"},
                                            {"version", 1}, {"latest", 1}, {"author", "h2"}, {"content", canvas}, {"canvas", 2}}).toJson();
            return true;
        }
        if (r.method == "GET" && (r.path == "/artifacts/ar_md" || r.path == "/artifacts/ar_plan")) {
            const bool plan = r.path.endsWith("plan");
            QJsonObject o{{"id", plan ? "ar_plan" : "ar_md"}, {"thread_id", "h2"}, {"title", plan ? "Plan" : "Notes"},
                          {"kind", plan ? "plan" : "markdown"}, {"version", 1}, {"latest", 1}, {"author", "h2"},
                          {"content", "# Heading\n\nSome *text*."}};
            if (plan) o["page"] = "<!doctype html><html><body><h1>Plan</h1></body></html>";
            out = QJsonDocument(o).toJson();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    w->resize(1480, 1000);
    mw.backend.openArtifact("ar_canvas", 0, false, true);
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QObject *big = viewer->property("panel").value<QObject *>();
    QTRY_VERIFY_WITH_TIMEOUT(big->property("canvas").toBool(), 20000);
    QQuickItem *editor = itemsNamed(qobject_cast<QQuickItem *>(big), "artifactEditor").value(0);
    QQuickItem *read = itemsNamed(qobject_cast<QQuickItem *>(big), "artifactReadText").value(0);
    QQuickItem *source = itemsNamed(qobject_cast<QQuickItem *>(big), "artifactReadSource").value(0);
    QVERIFY(editor && read && source);
    QCOMPARE(editor->property("text").toString(), QString());
    QCOMPARE(source->property("text").toString(), QString());
    big->setProperty("showSource", true); // the source: there while it shows
    QTRY_COMPARE(source->property("text").toString(), canvas);
    QCOMPARE(read->property("length").toInt(), 0);
    big->setProperty("showSource", false);
    QTRY_COMPARE(source->property("text").toString(), QString());
    QMetaObject::invokeMethod(big, "toggleEdit"); // an edit: the editor has it, and lets it go after
    QVERIFY(big->property("editing").toBool());
    QCOMPARE(editor->property("text").toString(), canvas);
    big->setProperty("editing", false);
    QCOMPARE(editor->property("text").toString(), QString());
    // Markdown is the read view itself: it stays through an edit (its place is kept)
    mw.backend.openArtifact("ar_md", 0, false, true);
    QTRY_COMPARE(big->property("a").toMap().value("id").toString(), QString("ar_md"));
    QTRY_VERIFY(read->property("text").toString().contains("Heading"));
    QMetaObject::invokeMethod(big, "toggleEdit");
    QVERIFY(big->property("editing").toBool());
    QVERIFY(read->property("text").toString().contains("Heading"));
    big->setProperty("editing", false);
    // from the Markdown (the read view showing) to the canvas: the read view never gets the
    // canvas's page, not even for a moment while the bindings catch up
    int canvasInRead = 0;
    QAction relay; // (a TextEdit's textChanged, to a lambda: through a slot)
    QObject::connect(&relay, &QAction::triggered, [&] { if (read->property("length").toInt() > 10000 || source->property("length").toInt() > 0) ++canvasInRead; });
    for (QQuickItem *text : {read, source})
        QVERIFY(QObject::connect(text, SIGNAL(textChanged()), &relay, SLOT(trigger())));
    mw.backend.openArtifact("ar_canvas", 0, false, true);
    QTRY_COMPARE(big->property("a").toMap().value("id").toString(), QString("ar_canvas"));
    QTRY_VERIFY_WITH_TIMEOUT(big->property("canvas").toBool(), 20000);
    QCOMPARE(canvasInRead, 0);
    QCOMPARE(read->property("length").toInt(), 0); // (rich text: an empty one is still its HTML shell)
    mw.backend.openArtifact("ar_md", 0, false, true);
    QTRY_COMPARE(big->property("a").toMap().value("id").toString(), QString("ar_md"));
    // a plan that shows as its page: its Markdown isn't laid out behind it
    mw.backend.openArtifact("ar_plan", 0, false, true);
    QTRY_COMPARE(big->property("a").toMap().value("id").toString(), QString("ar_plan"));
    QVERIFY(big->property("planPage").toBool());
    QTRY_VERIFY(!read->property("text").toString().contains("Heading")); // (rich text: an empty document)
    big->setProperty("showSource", true);
    QTRY_VERIFY(read->property("text").toString().contains("Heading"));
    QMetaObject::invokeMethod(big, "toggleEdit"); // its source, shown, stays through an edit
    QVERIFY(big->property("editing").toBool());
    QVERIFY(read->property("text").toString().contains("Heading"));
    big->setProperty("editing", false);
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A canvas edit the server's check refused is saved as a plain page, and the panel says why;
// a save it took as a canvas says nothing more.
void SwitchboardTests::artifactSavedAsPlainPageSaysWhy() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    int version = 1;
    QString refused = "artboard A has an onerror= handler";
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        QJsonObject o{{"id", "ar_md"}, {"thread_id", "h2"}, {"title", "Notes"}, {"kind", "markdown"},
                      {"version", version}, {"latest", version}, {"author", "h2"}, {"content", "# Notes"}};
        if (r.method == "GET" && r.path == "/artifacts/ar_md") {
            out = QJsonDocument(o).toJson();
            return true;
        }
        if (r.method == "PUT" && r.path == "/artifacts/ar_md") {
            o["version"] = ++version;
            o["content"] = r.body.value("content").toString();
            if (!refused.isEmpty())
                o["canvas_refused"] = refused;
            out = QJsonDocument(o).toJson();
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY(w);
    mw.backend.openArtifact("ar_md", 0, false, true);
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QObject *big = viewer->property("panel").value<QObject *>();
    QTRY_COMPARE(big->property("a").toMap().value("id").toString(), QString("ar_md"));
    QQuickItem *editor = itemsNamed(qobject_cast<QQuickItem *>(big), "artifactEditor").value(0);
    QObject *toast = itemsNamed(qobject_cast<QQuickItem *>(big), "artifactToast").value(0);
    QVERIFY(editor && toast);
    QMetaObject::invokeMethod(big, "toggleEdit");
    editor->setProperty("text", "# Notes, mine");
    QMetaObject::invokeMethod(big, "toggleEdit");
    QTRY_VERIFY(!big->property("editing").toBool());
    QTRY_COMPARE(toast->property("message").toString(), QString("Saved as a plain page: artboard A has an onerror= handler"));
    QVERIFY(!big->property("a").toMap().contains("canvas_refused")); // (said, not kept on the artifact)
    // taken as it was: nothing said
    refused.clear();
    toast->setProperty("message", "");
    QMetaObject::invokeMethod(big, "toggleEdit");
    editor->setProperty("text", "# Notes, mine again");
    QMetaObject::invokeMethod(big, "toggleEdit");
    QTRY_VERIFY(!big->property("editing").toBool());
    QTRY_COMPARE(big->property("a").toMap().value("version").toInt(), 3);
    QCOMPARE(toast->property("message").toString(), QString());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The Artifacts view (its pill, Ctrl+P): the project's artifacts listed on the left,
// the one picked on the right; closing it closes the artifact. A chat's card and the browser
// open the same view on that artifact, with the list beside it.
void SwitchboardTests::artifactsViewListAndPreview() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    mw.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/artifacts/ar_0123456789") {
            out = R"({"id":"ar_0123456789","title":"Plan: export chats","kind":"plan","version":2,"latest":2,"author":"user","content":"# Export chats\n\nBody of the plan.\n"})";
            return true;
        }
        if (r.method == "GET" && r.path.endsWith("/artifacts")) {
            out = R"([{"id":"ar_0123456789","title":"Plan: export chats","kind":"plan","version":2,"latest":2,"author":"user","updated":5}])";
            return true;
        }
        return false;
    };
    mw.backend.m_artifacts = {QVariantMap{{"id", "ar_0123456789"}, {"title", "Plan: export chats"}, {"kind", "plan"},
                                          {"version", 2}, {"latest", 2}, {"updated", 5}}};
    mw.backend.m_chat.apply(ev(2, "artifact", {{"id", "ar_0123456789"}, {"title", "Plan: export chats"},
                                               {"kind", "plan"}, {"version", 2}, {"action", "created"}}));
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
    auto named = [&](const QString &name) { const auto l = itemsNamed(w->contentItem(), name); return l; };
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QVERIFY(viewer);
    QVERIFY(!viewer->property("opened").toBool());
    winDo(w, "win.inspect('artifacts')"); // the Artifacts view: the list, none picked
    QTRY_VERIFY(viewer->property("opened").toBool());
    QCOMPARE(w->property("openView").toString(), QString("artifacts"));
    QTRY_COMPARE(named("artifactRow").size(), 1);
    QVERIFY(named("artifactList").first()->isVisible());
    QVERIFY(!mw.backend.artifact().contains("id"));
    QTest::qWait(250);
    mw.shot(w, "artifacts-list");

    // a row: the artifact on the right, the list stays beside it
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactRow").first()));
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    auto *big = qobject_cast<QQuickItem *>(viewer->property("panel").value<QObject *>());
    QVERIFY(big);
    QTRY_VERIFY(big->isVisible());
    QVERIFY(named("artifactList").first()->isVisible());
    QVERIFY2(big->width() > 850, qPrintable(QString::number(big->width()))); // (wide, beside the list)
    QVERIFY(named("artifactRow").first()->property("on").toBool());
    mw.shot(w, "artifact-modal");

    // the shared close button closes the view and the artifact with it
    const auto closes = named("artifactClose");
    QVERIFY(!closes.isEmpty());
    QVERIFY(!itemsNamed(closes.first(), "artifactCloseWash").isEmpty());
    QVERIFY(!itemsNamed(closes.first(), "artifactCloseIcon").isEmpty());
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(closes.first()));
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(!mw.backend.artifact().contains("id"));

    // and it opens again: from the view's list, from the chat's card and from the browser,
    // every path lands in the same view
    QTest::qWait(250);
    winDo(w, "win.inspect('artifacts')");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTest::qWait(250);
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactRow").first()));
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactClose").first()));
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QTRY_COMPARE(named("artifactCard").size(), 1); // (the card in the transcript)
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactCard").first()));
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactClose").first()));
    QTRY_VERIFY(!viewer->property("visible").toBool());
    winDo(w, "artifactsBrowser.opened ? artifactsBrowser.close() : artifactsBrowser.open()"); // the browser
    QTRY_COMPARE(named("artifactBrowserRow").size(), 1);
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactBrowserRow").first()));
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    QTRY_VERIFY(named("artifactBrowserRow").isEmpty()); // (the browser gets out of the way)
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactClose").first()));
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QVERIFY(!mw.backend.artifact().contains("id"));
    // deleted (by the user, here or elsewhere): its card stays as the record, with nothing to open
    QVERIFY(itemsNamed(named("artifactCard").first(), "artifactCardOpen").first()->isVisible());
    mw.backend.artifactsAreGone({"ar_0123456789"});
    QTRY_VERIFY(named("artifactCard").first()->property("gone").toBool());
    QVERIFY(!itemsNamed(named("artifactCard").first(), "artifactCardOpen").first()->isVisible());
    QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactCard").first()));
    QTest::qWait(300);
    QVERIFY(!viewer->property("visible").toBool());
    QVERIFY(!mw.backend.artifact().contains("id"));
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// The dismissal race: Popup.opened is false for the whole exit transition, so a guard on it
// would let a server-side artifactChanged land inside the exit, re-open the dismissed view
// and swallow its close. A refresh of the artifact being dismissed must not; a different
// artifact arriving must open; a click made in the window (stamped userOpen) must re-show.
void SwitchboardTests::artifactDismissRaceStaysDismissed() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    mw.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && r.path == "/artifacts/ar_0123456789") {
            out = R"({"id":"ar_0123456789","title":"Plan: export chats","kind":"plan","version":2,"latest":2,"author":"user","content":"# Export chats\n\nBody of the plan.\n"})";
            return true;
        }
        if (r.method == "GET" && r.path.endsWith("/artifacts")) {
            out = R"([{"id":"ar_0123456789","title":"Plan: export chats","kind":"plan","version":2,"latest":2,"author":"user","updated":5}])";
            return true;
        }
        return false;
    };
    mw.backend.m_artifacts = {QVariantMap{{"id", "ar_0123456789"}, {"title", "Plan: export chats"}, {"kind", "plan"},
                                          {"version", 2}, {"latest", 2}, {"updated", 5}}};
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto centre = [](QQuickItem *i) { return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint(); };
    auto named = [&](const QString &name) { return itemsNamed(w->contentItem(), name); };
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QVERIFY(viewer);
    auto openFromList = [&] { // (the Artifacts view, then its row)
        if (!viewer->property("opened").toBool()) {
            QTRY_VERIFY(!viewer->property("visible").toBool());
            winDo(w, "win.inspect('artifacts')");
            QTRY_VERIFY(viewer->property("opened").toBool());
            QTest::qWait(250);
        }
        QTRY_COMPARE(named("artifactRow").size(), 1);
        QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactRow").first()));
        QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    };
    auto dismiss = [&] {
        QTest::mouseClick(w, Qt::LeftButton, {}, centre(named("artifactClose").first()));
    };
    // (a) a server-side refresh of the artifact being dismissed: the dismissal finishes
    openFromList();
    dismiss();
    mw.backend.m_artifact = QVariantMap{{"id", "ar_0123456789"}, {"title", "Plan: export chats"}, {"kind", "plan"},
                                        {"version", 3}, {"latest", 3}}; // (as the agent-update refresh replaces it)
    QMetaObject::invokeMethod(&mw.backend, "artifactChanged"); // (inside the exit transition)
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QTRY_VERIFY(!mw.backend.artifact().contains("id"));
    QTest::qWait(300); // (well past the exit transition: nothing re-opened it)
    QVERIFY(!viewer->property("opened").toBool());
    QVERIFY(!mw.backend.artifact().contains("id"));

    // (a2) the refresh's reply landing after the view has closed (the agent-update event
    // asked while it was open): the artifact stays closed rather than popping back up
    {
        int asked = 0;
        const auto prev = mw.custom;
        mw.custom = [&asked, prev](const MockGitHost::Req &r, int &st, QByteArray &out) {
            if (r.method == "GET" && r.path == "/artifacts/ar_0123456789")
                ++asked;
            return prev(r, st, out);
        };
        mw.backend.openArtifact("ar_0123456789"); // (a refresh: user=false)
        QTRY_COMPARE(asked, 1);
        QTest::qWait(300);
        QVERIFY(!mw.backend.artifact().contains("id"));
        QVERIFY(!viewer->property("opened").toBool());
        QVERIFY(!viewer->property("visible").toBool());
        mw.custom = prev;
    }

    // (b) a different artifact arriving in the window opens the view (the exit is cancelled)
    openFromList();
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    dismiss();
    mw.backend.m_artifact = QVariantMap{{"id", "ar_other"}, {"title", "Other"}, {"kind", "plan"}, {"version", 1}, {"latest", 1}};
    QMetaObject::invokeMethod(&mw.backend, "artifactChanged");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_other"));
    dismiss();
    QTRY_VERIFY(!viewer->property("visible").toBool());
    QTRY_VERIFY(!mw.backend.artifact().contains("id"));

    // (c) a click made in the window re-shows the artifact it dismissed
    openFromList();
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    dismiss();
    mw.backend.openArtifact("ar_0123456789", 0, false, true); // (the mock answers: userOpen stamped)
    QTRY_VERIFY(viewer->property("opened").toBool());
    QTRY_COMPARE(mw.backend.artifact().value("id").toString(), QString("ar_0123456789"));
    QTest::qWait(300);
    QVERIFY(viewer->property("opened").toBool()); // (and it stays open: no dismissal left over)
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// A version opened before shows again without asking the server, only while the list says
// it is still the newest. The server's word that an artifact changed or was deleted drops
// what is kept of it at once (the list is only asked for then); the server going away and
// another project drop everything; and no more than eight versions are kept.
void SwitchboardTests::artifactCacheShowsOnlyWhatIsStillNewest() {
    MockGitHost host;
    QHash<QString, int> newest{{"ar_a", 1}, {"ar_b", 1}};
    auto rows = [&] {
        QJsonArray out;
        for (auto it = newest.constBegin(); it != newest.constEnd(); ++it)
            out.append(QJsonObject{{"id", it.key()}, {"project_id", "pj"}, {"title", it.key()}, {"kind", "markdown"}, {"version", it.value()}});
        return out;
    };
    host.custom = [&](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (r.method == "GET" && r.path == "/projects/pj/artifacts") {
            out = QJsonDocument(rows()).toJson();
            return true;
        }
        if (r.method != "GET" || !r.path.startsWith("/artifacts/"))
            return false;
        const QString id = r.path.mid(11);
        if (!newest.contains(id)) {
            status = 404;
            out = R"({"error":"not found"})";
            return true;
        }
        const int asked = QUrlQuery(r.query).queryItemValue("version").toInt();
        const int v = asked > 0 ? asked : newest.value(id);
        out = QJsonDocument(QJsonObject{{"id", id}, {"project_id", "pj"}, {"title", id}, {"kind", "markdown"}, {"version", v},
                                        {"content", QString("%1 v%2").arg(id).arg(v)}}).toJson();
        return true;
    };
    Backend b(host.url());
    b.m_projectId = "pj";
    b.m_connected = true;
    b.m_artifacts = rows().toVariantList();
    auto asks = [&](const QString &id) { return host.count("GET", "/artifacts/" + id); };
    auto click = [&](const QString &id) {
        b.m_artifact.clear();
        b.openArtifact(id, 0, false, true);
    };
    auto shows = [&](const QString &id, int version) {
        return b.artifact().value("id").toString() == id && b.artifact().value("version").toInt() == version
            && b.artifact().value("content").toString() == QString("%1 v%2").arg(id).arg(version);
    };
    // asked for once, then shown from memory, as a click's answer is (userOpen, latest)
    click("ar_a");
    QTRY_VERIFY(shows("ar_a", 1));
    QCOMPARE(asks("ar_a"), 1);
    click("ar_b");
    QTRY_VERIFY(shows("ar_b", 1));
    click("ar_a");
    QTRY_VERIFY(shows("ar_a", 1));
    QTest::qWait(60); // (nothing on its way either)
    QCOMPARE(asks("ar_a"), 1);
    QCOMPARE(b.artifact().value("userOpen").toBool(), true);
    QCOMPARE(b.artifact().value("latest").toInt(), 1);
    QVERIFY(b.m_artifactCache.contains("ar_a@1") && !b.m_artifactCache.value("ar_a@1").contains("userOpen")); // (what is kept is the answer, not the click)
    // a refresh (not a click) always asks
    {
        QSignalSpy shown(&b, &Backend::artifactChanged);
        b.openArtifact("ar_a");
        QTRY_COMPARE(shown.count(), 1);
        QCOMPARE(asks("ar_a"), 2);
    }
    // an answer asked for before word of a change isn't kept: it may be the version before it
    {
        QSignalSpy shown(&b, &Backend::artifactChanged);
        b.openArtifact("ar_a");
        b.handleEvent({{"id", 1}, {"type", "artifact"}, {"project_id", "pj"}, {"payload", QVariantMap{{"id", "ar_a"}, {"version", 1}, {"action", "updated"}, {"by", "user"}}}});
        QVERIFY(!b.m_artifactCache.contains("ar_a@1"));
        QTRY_COMPARE(shown.count(), 1); // (the answer came, and shows)
        QCOMPARE(asks("ar_a"), 3);
        QVERIFY(!b.m_artifactCache.contains("ar_a@1"));
        QVERIFY(b.m_artifactCache.contains("ar_b@1")); // (another artifact's stays)
        click("ar_a");
        QTRY_VERIFY(shows("ar_a", 1));
        QCOMPARE(asks("ar_a"), 4);
        QVERIFY(b.m_artifactCache.contains("ar_a@1"));
    }
    // the server says it changed: a click before the list has answered asks, and shows v2
    newest["ar_a"] = 2;
    b.m_artifact.clear();
    b.handleEvent({{"id", 2}, {"type", "artifact"}, {"project_id", "pj"}, {"payload", QVariantMap{{"id", "ar_a"}, {"version", 2}, {"action", "updated"}, {"by", "h1"}}}});
    QVERIFY(!b.m_artifactCache.contains("ar_a@1"));
    QVERIFY(b.m_artifactCache.contains("ar_b@1")); // (another artifact's stays)
    QCOMPARE(b.m_artifacts.size(), 2); // (the list hasn't answered yet: it still says v1)
    click("ar_a");
    QTRY_VERIFY(shows("ar_a", 2));
    QCOMPARE(asks("ar_a"), 5);
    QTRY_COMPARE(b.artifact().value("latest").toInt(), 2);
    // with the list's new word, v2 shows from memory
    QTRY_VERIFY(b.m_artifacts.size() == 2 && std::any_of(b.m_artifacts.cbegin(), b.m_artifacts.cend(), [](const QVariant &a) {
        return a.toMap().value("id").toString() == QString("ar_a") && a.toMap().value("version").toInt() == 2;
    }));
    click("ar_a");
    QTRY_VERIFY(shows("ar_a", 2));
    QTest::qWait(60);
    QCOMPARE(asks("ar_a"), 5);
    // a version the list doesn't name as the newest is never shown for it
    for (QVariant &row : b.m_artifacts) {
        QVariantMap m = row.toMap();
        if (m.value("id").toString() == QString("ar_b"))
            m["version"] = 5;
        row = m;
    }
    click("ar_b");
    QTRY_COMPARE(asks("ar_b"), 2);
    QTRY_VERIFY(shows("ar_b", 1)); // (the mock still has v1: what the server answered shows)
    // deleted: what was kept of it goes with the server's word, and a click asks (and is told)
    newest.remove("ar_b");
    QSignalSpy failed(&b, &Backend::artifactOpenFailed);
    b.handleEvent({{"id", 3}, {"type", "artifacts_deleted"}, {"project_id", "pj"}, {"payload", QVariantMap{{"ids", QVariantList{"ar_b"}}}}});
    QVERIFY(!b.m_artifactCache.contains("ar_b@1"));
    QVERIFY(b.m_artifactCache.contains("ar_a@2"));
    click("ar_b");
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.first().first().toString(), QString("ar_b"));
    QVERIFY(!b.artifact().contains("id"));
    // the server going away, or another project: nothing is kept
    QVERIFY(!b.m_artifactCache.isEmpty());
    b.setConnected(false);
    QVERIFY(b.m_artifactCache.isEmpty() && b.m_artifactCacheOrder.isEmpty());
    b.m_connected = true;
    b.cacheArtifact(QVariantMap{{"id", "ar_a"}, {"version", 2}, {"content", "x"}});
    QCOMPARE(b.m_artifactCache.size(), 1);
    b.switchProject("pj_other");
    QVERIFY(b.m_artifactCache.isEmpty() && b.m_artifactCacheOrder.isEmpty());
    // the last eight versions, and the oldest goes first; one opened again counts as new
    for (int i = 1; i <= 8; ++i)
        b.cacheArtifact(QVariantMap{{"id", "ar_n"}, {"version", i}, {"content", QString::number(i)}});
    b.cacheArtifact(QVariantMap{{"id", "ar_n"}, {"version", 1}, {"content", "1"}}); // (v1 again: the newest now)
    b.cacheArtifact(QVariantMap{{"id", "ar_n"}, {"version", 9}, {"content", "9"}});
    QCOMPARE(b.m_artifactCache.size(), 8);
    QCOMPARE(b.m_artifactCacheOrder.size(), 8);
    QVERIFY(b.m_artifactCache.contains("ar_n@1") && !b.m_artifactCache.contains("ar_n@2") && b.m_artifactCache.contains("ar_n@9"));
    // and about 24 MB of text at most (12 million characters), the one just opened always kept
    b.dropArtifactCache();
    for (int i = 1; i <= 3; ++i)
        b.cacheArtifact(QVariantMap{{"id", "ar_big"}, {"version", i}, {"content", QString(5 * 1024 * 1024, QChar('x'))}});
    QCOMPARE(b.m_artifactCache.size(), 2);
    QVERIFY(!b.m_artifactCache.contains("ar_big@1"));
    b.cacheArtifact(QVariantMap{{"id", "ar_huge"}, {"version", 1}, {"content", QString(13 * 1024 * 1024, QChar('x'))}});
    QCOMPARE(b.m_artifactCacheOrder, QStringList{"ar_huge@1"});
    // nothing without an id or a version
    b.cacheArtifact(QVariantMap{{"id", "ar_x"}});
    b.cacheArtifact(QVariantMap{{"version", 3}});
    QCOMPARE(b.m_artifactCache.size(), 1);
}

// What agents write for an artifact, [Title](artifact:<id>), stays a link and names it.
void SwitchboardTests::artifactLinksOpenOnlyArtifactIds() {
    QCOMPARE(Backend::artifactLinkId("artifact:ar_0123456789"), QString("ar_0123456789"));
    QCOMPARE(Backend::artifactLinkId("artifact://ar_abcdef0123/"), QString("ar_abcdef0123"));
    QCOMPARE(Backend::artifactLinkId("ARTIFACT:AR_ABCDEF0123"), QString("ar_abcdef0123"));
    for (const char *bad : {"artifact:", "artifact:ar_xyz", "artifact:ar_0123456789?x=1", "artifact:../ar_0123456789",
                            "artifact:ar_0123456789/../../etc", "https://ar_0123456789", "artifact:t0123456789"})
        QCOMPARE(Backend::artifactLinkId(bad), QString());
    Theme theme(QDir::tempPath() + "/sb-no-theme");
    Markdown md(&theme);
    QVERIFY(md.render("See [the plan](artifact:ar_0123456789).", 14).contains("href=\"artifact:ar_0123456789\""));
}

// An agent's delete is one system line with the reason, and the cards of what it deleted
// stay, marked deleted.
void SwitchboardTests::artifactsDeletedIsOneSystemLine() {
    ChatModel m;
    m.apply(ev(1, "artifact", {{"id", "ar1"}, {"title", "Plan"}, {"version", 1}, {"action", "created"}}));
    m.apply(ev(2, "artifacts_deleted", {{"ids", QVariantList{"ar1", "ar2"}}, {"titles", QVariantList{"Plan", "Notes"}},
                                        {"count", 2}, {"reason", "the user asked to clean up"}, {"by", "t1"}}));
    QCOMPARE(m.rowCount(), 2);
    QCOMPARE(m.items()[0].status, QString("deleted"));
    const auto &line = m.items()[1];
    QCOMPARE(line.kind, QString("system"));
    QCOMPARE(line.title, QString("Deleted 2 artifacts: the user asked to clean up"));
    QCOMPARE(line.detail, QString("Plan, Notes"));
    QCOMPARE(line.meta.value("icon").toString(), QString("delete"));
    m.apply(ev(3, "artifacts_deleted", {{"ids", QVariantList{"ar3"}}, {"titles", QVariantList{"Spec"}}, {"count", 1}, {"reason", ""}}));
    QCOMPARE(m.items()[2].title, QString("Deleted an artifact"));
}

// In the tidy view (the default) the line arrives in the middle of a run of steps, and
// stays a row of its own: the steps around it fold, it doesn't.
void SwitchboardTests::artifactsDeletedStaysVisibleInARun() {
    ChatModel m;
    m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_artifact_delete"}, {"status", "in_progress"}}));
    m.apply(ev(1, "artifacts_deleted", {{"ids", QVariantList{"ar1"}}, {"titles", QVariantList{"Plan"}}, {"count", 1}, {"reason", "asked"}}));
    m.apply(ev(2, "tool_call", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_artifact_delete"}, {"status", "completed"}}));
    m.apply(ev(0, "tool_progress", {{"id", "c2"}, {"kind", "read"}, {"title", "README.md"}, {"status", "in_progress"}}));
    m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "README.md"}, {"status", "completed"}}));
    m.apply(ev(4, "run_finished", {}));
    QStringList kinds;
    for (const auto &it : m.items())
        kinds << it.kind;
    QCOMPARE(kinds, (QStringList{"work", "system", "work"}));
    QCOMPARE(m.items()[1].title, QString("Deleted an artifact: asked"));
    QCOMPARE(ChatModel::stage("other", "switchboard_artifact_delete"), QString("Deleting artifacts"));
    QCOMPARE(ChatModel::stage("other", "switchboard_artifact_search"), QString("Looking through artifacts"));
    QCOMPARE(ChatModel::stage("other", "switchboard_artifact_create"), QString("Writing an artifact"));
}

// An artifact that is gone marks its card in the open chat "deleted" whoever deleted it: the
// user's own delete has no row in any transcript (its event names no chat and isn't kept),
// so the event, the delete's own answer and a 404 for a card's version all say it the same
// way; a video's notes on this computer go with it.
void SwitchboardTests::artifactGoneMarksItsCard() {
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    b.m_projectId = "pj";
    QDir(Backend::videoNotesDir()).removeRecursively();
    for (const char *id : {"ar_a", "ar_b", "ar_c"})
        b.m_chat.apply(ev(qint64(id[3]), "artifact", {{"id", id}, {"title", "Clip"}, {"kind", "video"}, {"version", 1}, {"action", "created"}}));
    auto status = [&](const char *id) { // the card's, as the transcript shows it
        for (int r = 0; r < b.m_chat.rowCount(); ++r) {
            const QModelIndex i = b.m_chat.index(r);
            if (i.data(ChatModel::KindRole).toString() == "artifact" && i.data(ChatModel::MetaRole).toMap().value("id").toString() == QLatin1String(id))
                return i.data(ChatModel::StatusRole).toString();
        }
        return QString("none");
    };
    QCOMPARE(status("ar_a"), QString("created"));
    QCOMPARE(b.setVideoNotes("ar_a", {{"drafts", QVariantMap{{"1", QVariantList{QVariantMap{{"uid", "n1"}, {"text", "x"}}}}}}}), QString());
    QCOMPARE(b.videoDraftCount("ar_a"), 1);
    QSignalSpy gone(&b, &Backend::artifactsGone);
    QSignalSpy rows(&b.m_chat, &QAbstractItemModel::dataChanged);
    // the user's delete, as the server tells every app: no thread, by the user
    b.handleEvent({{"id", 9}, {"type", "artifacts_deleted"}, {"project_id", "pj"}, {"thread_id", ""},
                   {"payload", QVariantMap{{"ids", QVariantList{"ar_a"}}, {"titles", QVariantList{"Clip"}}, {"by", "user"}}}});
    QCOMPARE(status("ar_a"), QString("deleted"));
    QCOMPARE(status("ar_b"), QString("created"));
    QCOMPARE(rows.size(), 1);
    QCOMPARE(gone.size(), 1);
    QCOMPARE(gone.first().first().toStringList(), QStringList{"ar_a"});
    QCOMPARE(b.videoDraftCount("ar_a"), 0);
    QVERIFY(!QFile::exists(Backend::videoNotesDir() + "/ar_a.json"));
    const int count = b.m_chat.rowCount();
    b.artifactsAreGone({"ar_a"}); // (said again, as the delete's own answer does: nothing more)
    QCOMPARE(rows.size(), 1);
    QCOMPARE(b.m_chat.rowCount(), count); // (no "Deleted an artifact" row: the user did it)
    // a card of a reloaded chat asks for its version: the server no longer has it
    host.artifacts.insert("ar_c", QJsonObject{{"id", "ar_c"}, {"version", 1}});
    b.fetchArtifact("ar_b", 1, {});
    b.fetchArtifact("ar_c", 1, {});
    QTRY_COMPARE(status("ar_b"), QString("deleted"));
    QTRY_COMPARE(host.count("GET", "/artifacts/ar_c"), 1);
    QTest::qWait(50);
    QCOMPARE(status("ar_c"), QString("created"));
}
