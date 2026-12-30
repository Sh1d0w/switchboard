#include "switchboard_tests.h"

// Documents' previews in the transcript (switchboard-core: client-contract.md, "Document
// previews"): the user's attachments and an agent's files keep `preview` (and an agent's
// `path`); attachment_preview updates every card of that file in the chat, makes no row of
// its own, and reaches a card made after it.
void SwitchboardTests::documentPreviewsInTheModel() {
    const QString doc(64, 'd'), pdf(64, 'e'), deck(64, 'f');
    const QVariantMap pending{{"state", "pending"}, {"unit", "page"}};
    const QVariantMap ready{{"state", "ready"}, {"sha", pdf}, {"pages", 3}, {"unit", "page"}, {"size", 2048}};
    const QVariantMap deckReady{{"state", "ready"}, {"sha", QString(64, '9')}, {"pages", 4}, {"unit", "slide"}, {"size", 4096}};
    const QVariantList history{
        ev(1, "user_message", {{"text", "the brief"}, {"attachments", QVariantList{QVariantMap{{"sha", doc}, {"name", "brief.docx"}, {"mime", "application/zip"}, {"size", 9000}, {"preview", pending}}}}}),
        ev(2, "media", {{"sha", deck}, {"name", "deck.pptx"}, {"mime", "application/zip"}, {"size", 5000}, {"caption", "the deck"}, {"path", "/work/out/deck.pptx"}, {"preview", deckReady}}),
        ev(3, "media", {{"sha", doc}, {"name", "brief.docx"}, {"mime", "application/zip"}, {"size", 9000}, {"from", "th_agent"}, {"role", "writer"}, {"title", "Writer"}, {"path", "/work/brief.docx"}, {"preview", pending}}),
        ev(4, "attachment_preview", {{"sha", doc}, {"preview", ready}}),
    };
    ChatModel m;
    m.load(history);
    QCOMPARE(m.items().size(), 3); // (the preview made no row)
    QCOMPARE(m.items()[0].meta.value("attachments").toList().at(0).toMap().value("preview").toMap(), ready);
    QCOMPARE(m.items()[1].meta.value("preview").toMap(), deckReady);
    QCOMPARE(m.items()[1].meta.value("path").toString(), QString("/work/out/deck.pptx"));
    const QVariantMap helperFile = m.items()[2].meta.value("items").toList().at(0).toMap();
    QCOMPARE(helperFile.value("preview").toMap(), ready);
    QCOMPARE(helperFile.value("path").toString(), QString("/work/brief.docx"));
    QCOMPARE(helperFile.value("from").toString(), QString("th_agent"));
    // live, the same; a failure after it too
    ChatModel live;
    for (const auto &e : history)
        live.apply(e.toMap());
    QCOMPARE(live.items().size(), 3);
    QCOMPARE(live.items()[0].meta.value("attachments").toList().at(0).toMap().value("preview").toMap(), ready);
    const QVariantMap failed{{"state", "failed"}, {"unit", "page"}, {"error", "LibreOffice couldn't open brief.docx"}};
    QSignalSpy changed(&live, &QAbstractItemModel::dataChanged);
    QVERIFY(live.apply(ev(5, "attachment_preview", {{"sha", doc}, {"preview", failed}})));
    QCOMPARE(changed.count(), 2); // (the user's row and the agent's)
    QCOMPARE(live.items()[0].meta.value("attachments").toList().at(0).toMap().value("preview").toMap(), failed);
    QVERIFY(!live.apply(ev(6, "attachment_preview", {{"sha", doc}, {"preview", failed}}))); // (twice: nothing new)
    // an event before its card (the file sent again later, or history paged): the card gets it
    ChatModel early;
    early.apply(ev(1, "attachment_preview", {{"sha", doc}, {"preview", ready}}));
    QCOMPARE(early.items().size(), 0);
    early.apply(ev(2, "user_message", {{"text", "again"}, {"attachments", QVariantList{QVariantMap{{"sha", doc}, {"name", "brief.docx"}, {"preview", pending}}}}}));
    QCOMPARE(early.items()[0].meta.value("attachments").toList().at(0).toMap().value("preview").toMap(), ready);
    // an older server: no preview, nothing added
    ChatModel old;
    old.apply(ev(1, "media", {{"sha", deck}, {"name", "deck.pptx"}, {"mime", "application/zip"}, {"size", 5000}}));
    QVERIFY(!old.items()[0].meta.contains("preview"));
}

// A document's card: its first page drawn from the preview PDF (fetched once into the cache),
// the page count (read from the PDF when the server gave none), the name, and the states:
// preparing, no preview (with the server's reason), a PDF that won't open or download.
void SwitchboardTests::documentCardShowsFirstPage() {
    TempCache cache;
    MockGitHost host;
    const QString pdfA(64, 'a'), pdfB(64, 'b'), broken(64, 'c'), missing(64, '0');
    serveBlobs(host, {{pdfA, tinyPdf({QSizeF(612, 792), QSizeF(612, 792), QSizeF(612, 792)})},
                      {pdfB, tinyPdf({QSizeF(960, 540), QSizeF(960, 540)})},
                      {broken, "not a pdf at all"}});
    AppHarness h(host.url(), "dark", 900, 760);
    QVERIFY2(h.load(R"(Rectangle {
            color: Ui.bg
            Flow {
                x: 20; y: 20; width: 860; spacing: 16
                DocumentCard { objectName: "report"; file: ({ sha: "1111111111111111111111111111111111111111111111111111111111111111", name: "report.pdf", mime: "application/pdf", size: 3000,
                                                           preview: { state: "ready", sha: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", unit: "page", size: 3000 } }) }
                DocumentCard { objectName: "deck"; file: ({ sha: "2222222222222222222222222222222222222222222222222222222222222222", name: "Quarterly review.pptx", size: 812000,
                                                         preview: { state: "ready", sha: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", pages: 2, unit: "slide", size: 2000 } }) }
                DocumentCard { objectName: "pending"; file: ({ sha: "3333333333333333333333333333333333333333333333333333333333333333", name: "brief.docx", size: 9000, preview: { state: "pending", unit: "page" } }) }
                DocumentCard { objectName: "failed"; file: ({ sha: "4444444444444444444444444444444444444444444444444444444444444444", name: "locked.docx", size: 9000,
                                                           preview: { state: "failed", unit: "page", error: "LibreOffice could not open locked.docx: damaged, or protected by a password?" } }) }
                DocumentCard { objectName: "broken"; file: ({ sha: "5555555555555555555555555555555555555555555555555555555555555555", name: "odd.pdf", size: 16,
                                                           preview: { state: "ready", sha: "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc", unit: "page", size: 16 } }) }
                DocumentCard { objectName: "gone"; file: ({ sha: "6666666666666666666666666666666666666666666666666666666666666666", name: "gone.docx", size: 16,
                                                         preview: { state: "ready", sha: "0000000000000000000000000000000000000000000000000000000000000000", pages: 1, unit: "page", size: 16 } }) }
                DocumentCard { objectName: "strange"; file: ({ sha: "7777777777777777777777777777777777777777777777777777777777777777", name: "x.docx", size: 16, preview: { state: "melted" } }) }
            }
        })"), qPrintable(h.warnings.join("\n")));
    auto card = [&](const char *name) { return qobject_cast<QQuickItem *>(h.find(name)); };
    auto shown = [&](const char *name, const char *part) {
        QQuickItem *t = itemsNamed(card(name), part).value(0);
        return t && t->isVisible() ? t->property("text").toString() : QString();
    };
    // the PDF: fetched, its first page drawn, "3 pages" read from it
    QTRY_COMPARE_WITH_TIMEOUT(card("report")->property("phase").toString(), QString("ready"), 8000);
    QCOMPARE(host.count("GET", "/blobs/" + pdfA), 1);
    QQuickItem *page = itemsNamed(card("report"), "documentFirstPage").value(0);
    QVERIFY(page && page->isVisible());
    QCOMPARE(page->property("status").toInt(), 1); // (Image.Ready)
    QVERIFY(page->property("paintedWidth").toDouble() > 200);
    QCOMPARE(shown("report", "documentName"), QString("report.pdf"));
    QCOMPARE(shown("report", "documentFacts"), QString("3 pages · PDF · 3 KB"));
    // a deck: its slides, wide
    QTRY_COMPARE_WITH_TIMEOUT(card("deck")->property("phase").toString(), QString("ready"), 8000);
    QCOMPARE(shown("deck", "documentFacts"), QString("2 slides · PPTX · 793 KB"));
    QQuickItem *deckThumb = itemsNamed(card("deck"), "documentThumb").value(0);
    QVERIFY(deckThumb->height() < deckThumb->width() * 0.6);
    // preparing, and no preview: said on the card
    QCOMPARE(card("pending")->property("phase").toString(), QString("pending"));
    QCOMPARE(shown("pending", "documentState"), QString("Preparing preview…"));
    QCOMPARE(shown("failed", "documentState"), QString("No preview: LibreOffice could not open locked.docx: damaged, or protected by a password?"));
    QTRY_COMPARE_WITH_TIMEOUT(shown("broken", "documentState"), QString("No preview: this PDF can't be opened"), 8000);
    QTRY_VERIFY_WITH_TIMEOUT(shown("gone", "documentState").startsWith("No preview: couldn't download it ("), 8000);
    QCOMPARE(shown("strange", "documentState"), QString("No preview"));
    QCOMPARE(host.count("GET", "/blobs/" + missing), 1);
    // a click on a card without a preview opens the file itself, as its chip did
    QDesktopServices::setUrlHandler("file", this, "opened");
    auto unhandle = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
    m_opened.clear();
    serveBlobs(host, {{QString(64, '4'), "the docx"}});
    h.click(card("failed"));
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + QString(64, '4')) == 1, 4000);
    // a ready one opens the page viewer
    QSignalSpy opened(card("report"), SIGNAL(openDocument(QVariant)));
    h.click(card("report"));
    QTRY_COMPARE(opened.count(), 1);
    const QVariant arg = opened.at(0).at(0);
    const QVariantMap info = arg.metaType() == QMetaType::fromType<QJSValue>() ? arg.value<QJSValue>().toVariant().toMap() : arg.toMap();
    QVERIFY(info.value("pdfUrl").toString().startsWith("file://"));
    QCOMPARE(info.value("name").toString(), QString("report.pdf"));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    h.shot("document-cards");
}

// In the transcript: the user's document card says "Preparing preview…" until
// attachment_preview comes, then shows its first page; an agent's media row is a card too,
// and an older server's file stays a chip.
void SwitchboardTests::attachmentPreviewEventUpdatesCard() {
    TempCache cache;
    MockGitHost host;
    const QString doc(64, 'd'), pdf(64, 'e'), deck(64, 'f'), deckPdf(64, '9');
    serveBlobs(host, {{pdf, tinyPdf({QSizeF(595, 842), QSizeF(595, 842)})}, {deckPdf, tinyPdf({QSizeF(960, 540)}, {"Roadmap"})}});
    AppHarness h(host.url(), "dark", 860, 900);
    h.backend.m_chat.load({
        ev(1, "user_message", {{"text", "Here's the brief, what do you think?"},
                               {"attachments", QVariantList{QVariantMap{{"sha", doc}, {"name", "brief.docx"}, {"mime", "application/vnd.openxmlformats-officedocument.wordprocessingml.document"}, {"size", 24000},
                                                                       {"preview", QVariantMap{{"state", "pending"}, {"unit", "page"}}}}}}}),
        ev(2, "media", {{"sha", deck}, {"name", "roadmap.pptx"}, {"mime", "application/vnd.openxmlformats-officedocument.presentationml.presentation"}, {"size", 51000}, {"caption", "The roadmap deck"},
                        {"path", "/work/out/roadmap.pptx"}, {"preview", QVariantMap{{"state", "ready"}, {"sha", deckPdf}, {"pages", 1}, {"unit", "slide"}, {"size", 2000}}}}),
        ev(3, "media", {{"sha", QString(64, '8')}, {"name", "notes.docx"}, {"mime", "application/zip"}, {"size", 900}, {"caption", "older server"}}),
    });
    QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; spacing: 6; model: backend.chat; delegate: MessageDelegate { columnWidth: 760 } } }"),
             qPrintable(h.warnings.join("\n")));
    auto cards = [&] { return itemsNamed(h.view.contentItem(), "documentCard"); };
    QTRY_COMPARE(cards().size(), 2);
    QQuickItem *mine = cards().at(0), *agents = cards().at(1);
    QCOMPARE(mine->property("phase").toString(), QString("pending"));
    QVERIFY(h.texts().contains("Preparing preview…"));
    QTRY_COMPARE_WITH_TIMEOUT(agents->property("phase").toString(), QString("ready"), 8000);
    QVERIFY(h.texts().contains("notes.docx")); // (no preview: its chip)
    // the preview is made: the card shows its first page
    h.backend.m_chat.apply(ev(4, "attachment_preview", {{"sha", doc}, {"preview", QVariantMap{{"state", "ready"}, {"sha", pdf}, {"pages", 2}, {"unit", "page"}, {"size", 1500}}}}));
    QTRY_COMPARE_WITH_TIMEOUT(cards().at(0)->property("phase").toString(), QString("ready"), 8000);
    QVERIFY(h.texts().contains("2 pages · DOCX · 23 KB"));
    // where a comment goes and with which path: the card says
    QVariant info;
    QMetaObject::invokeMethod(cards().at(1), "documentInfo", Q_RETURN_ARG(QVariant, info));
    const QVariantMap d = info.metaType() == QMetaType::fromType<QJSValue>() ? info.value<QJSValue>().toVariant().toMap() : info.toMap();
    QCOMPARE(d.value("agentFile").toBool(), true);
    QCOMPARE(d.value("path").toString(), QString("/work/out/roadmap.pptx"));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    h.shot("document-cards-transcript");
}

// The message a document comment sends: the file, the page (or slide), the part as words and
// as sbdoc's --box, the command that reads it, then the comment. Names lose brackets and
// backticks and are cut at 120; a path is quoted for the shell and fenced for markdown.
void SwitchboardTests::documentCommentText() {
    QmlHarness h(800, 600);
    QVERIFY2(h.load("import QtQuick\nItem { DocumentViewer { objectName: \"viewer\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *v = h.find("viewer");
    QVERIFY(v);
    auto compose = [&](const QString &name, const QString &unit, int page, const QVariant &box, const QString &path, const QString &note) {
        QVariant out;
        QMetaObject::invokeMethod(v, "compose", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, name), Q_ARG(QVariant, unit), Q_ARG(QVariant, page),
                                  Q_ARG(QVariant, box), Q_ARG(QVariant, path), Q_ARG(QVariant, note));
        return out.toString();
    };
    auto norm = [&](const QVariantList &b) {
        QVariant out;
        QMetaObject::invokeMethod(v, "normBox", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QVariant(b)));
        return out.value<QJSValue>().toVariant().toList();
    };
    const QVariantList box = norm({0.1004, 0.2996, 0.5, 0.1234});
    QCOMPARE(box, (QVariantList{0.1, 0.3, 0.5, 0.12}));
    QCOMPARE(compose("report.docx", "page", 3, box, "/work/.attachments/ab12cd34ef56/report.docx", "  Too long, cut it in half.  "),
             QString("Feedback on report.docx, page 3, the part 10% from the left, 30% from the top, 50% wide, 12% high "
                     "(`sbdoc text '/work/.attachments/ab12cd34ef56/report.docx' --pages 3 --box 0.10,0.30,0.50,0.12`):\n\nToo long, cut it in half."));
    QCOMPARE(compose("deck.pptx", "slide", 2, QVariant(), "/work/out/deck.pptx", "More air"),
             QString("Feedback on deck.pptx, slide 2 (`sbdoc text '/work/out/deck.pptx' --pages 2`):\n\nMore air"));
    // no path (an agent's file from an older server): no command
    QCOMPARE(compose("deck.pptx", "slide", 1, QVariant(), "", "Hi"), QString("Feedback on deck.pptx, slide 1:\n\nHi"));
    // quoting: a ' in the path, a backtick in it (a longer fence), the name cleaned
    QCOMPARE(compose("Q3 [draft]\n it's `v2`.docx", "page", 2, QVariant(), "/work/.attachments/aaaaaaaaaaaa/Q3 [draft] it's `v2`.docx", "Tighten"),
             QString("Feedback on Q3 draft it's v2.docx, page 2 (`` sbdoc text '/work/.attachments/aaaaaaaaaaaa/Q3 [draft] it'\\''s `v2`.docx' --pages 2 ``):\n\nTighten"));
    const QString longName = QString("a").repeated(130) + ".pdf";
    QVERIFY(compose(longName, "page", 1, QVariant(), "", "x").startsWith("Feedback on " + QString("a").repeated(119) + "…, page 1:"));
    // boxes: kept on the page; under 1% either way, the whole page
    QCOMPARE(norm({0.9, 0.95, 0.5, 0.5}), (QVariantList{0.9, 0.95, 0.1, 0.05}));
    QCOMPARE(norm({-0.2, 0.1, 0.4, 0.3}), (QVariantList{0.0, 0.1, 0.4, 0.3}));
    // rounded half up, and the rounded box still ends on the page: 12.5% + 87.5% is 13% + 87%
    // (Android's DocComments.norm gives the same)
    QCOMPARE(norm({0.125, 0.25, 0.875, 0.5}), (QVariantList{0.13, 0.25, 0.87, 0.5}));
    QCOMPARE(norm({0.125, -0.1, 1.2, 0.334}), (QVariantList{0.13, 0.0, 0.87, 0.33}));
    QVERIFY(norm({0.2, 0.2, 0.005, 0.5}).isEmpty());
    QVERIFY(norm({0.2, 0.2, 0.5, 0.009}).isEmpty());
    // the user's upload: the server's AttachmentPath; an agent's file: its path, or none
    auto path = [&](const QVariantMap &d) {
        QVariant out;
        QMetaObject::invokeMethod(v, "agentPath", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, QVariant(d)));
        return out.toString();
    };
    QCOMPARE(path({{"sha", QString("ab12cd34ef56") + QString(52, '0')}, {"name", "report.docx"}}), QString("/work/.attachments/ab12cd34ef56/report.docx"));
    QCOMPARE(path({{"sha", QString(64, '1')}, {"name", "d.pptx"}, {"agentFile", true}, {"path", "/work/d.pptx"}}), QString("/work/d.pptx"));
    QCOMPARE(path({{"sha", QString(64, '1')}, {"name", "d.pptx"}, {"agentFile", true}}), QString());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The page viewer: pages one under the other with their thumbnails, "Page 1 of 3", keys
// (PgDn/End/Home), zoom (+, -, Ctrl+0), text selection to copy, then comments: a box dragged
// on a page and a click on a page, each sent at once as its own message to the right chat,
// with a client id kept for a retry; a pin each; Esc closes the pop-up, then the tool, then
// the viewer.
void SwitchboardTests::commentOnABoxSendsPageAndBox() {
    TempCache cache;
    MockGitHost host;
    const QString doc = QString("ab12cd34ef56") + QString(52, '1'), pdf(64, 'e');
    serveBlobs(host, {{pdf, tinyPdf({QSizeF(612, 792), QSizeF(612, 792), QSizeF(612, 792)}, {"Quarterly results", "Revenue grew", "Next steps"})}});
    AppHarness h(host.url(), "light", 1100, 820);
    h.backend.m_threads.insert("th_user", QVariantMap{{"id", "th_user"}, {"project_id", "pj"}, {"title", "Plan the launch"}, {"kind", "orchestrator"}});
    h.backend.m_threads.insert("th_agent", QVariantMap{{"id", "th_agent"}, {"project_id", "pj"}, {"parent_id", "th_user"}, {"title", "Write the report"}, {"kind", "sub"}, {"role", "writer"}});
    h.backend.m_threadId = "th_user";
    QVERIFY2(h.load("Item { DocumentViewer { objectName: \"viewer\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *v = h.find("viewer");
    auto show = [&](const QVariantMap &d) { QMetaObject::invokeMethod(v, "show", Q_ARG(QVariant, QVariant(d))); };
    show({{"sha", doc}, {"name", "report.docx"}, {"size", 24000}, {"thread", "th_user"},
          {"preview", QVariantMap{{"state", "ready"}, {"sha", pdf}, {"pages", 3}, {"unit", "page"}, {"size", 2000}}}});
    QVERIFY(v->property("shown").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(v->property("pageCount").toInt(), 3, 8000);
    auto pages = [&] { return itemsNamed(h.view.contentItem(), "documentPage"); };
    QTRY_COMPARE(pages().size(), 3);
    auto label = [&] { return itemsNamed(h.view.contentItem(), "documentPageLabel").value(0)->property("text").toString(); };
    QCOMPARE(label(), QString("Page 1 of 3"));
    QTRY_VERIFY_WITH_TIMEOUT(!itemsNamed(pages().at(0), "documentPageImage").isEmpty()
                             && itemsNamed(pages().at(0), "documentPageImage").value(0)->property("status").toInt() == 1, 8000);
    QCOMPARE(itemsNamed(h.view.contentItem(), "documentThumbs").value(0)->isVisible(), true);
    h.shot("document-viewer");
    // keys
    QTRY_VERIFY(qobject_cast<QQuickItem *>(v)->hasActiveFocus());
    h.key(Qt::Key_PageDown);
    QTRY_COMPARE(label(), QString("Page 2 of 3"));
    h.key(Qt::Key_End);
    QTRY_COMPARE(label(), QString("Page 3 of 3"));
    h.key(Qt::Key_Home);
    QTRY_COMPARE(label(), QString("Page 1 of 3"));
    // zoom: + and -, Ctrl+0 back to the width
    const double w0 = pages().at(0)->width();
    h.key(Qt::Key_Plus);
    QTRY_VERIFY(pages().at(0)->width() > w0 * 1.2);
    QCOMPARE(itemsNamed(h.view.contentItem(), "documentZoom").value(0)->property("text").toString(), QString("125%"));
    // (the view is placed with the zoom, not a frame later: wider than the view, its middle shows)
    QQuickItem *flick = itemsNamed(h.view.contentItem(), "documentPages").value(0);
    QVERIFY(flick);
    QVERIFY(flick->property("contentWidth").toReal() > flick->width());
    QCOMPARE(flick->property("contentX").toReal(), (flick->property("contentWidth").toReal() - flick->width()) / 2);
    h.key(Qt::Key_0, Qt::ControlModifier);
    QCOMPARE(pages().at(0)->width(), w0);
    QCOMPARE(flick->property("contentWidth").toReal(), flick->width());
    QCOMPARE(flick->property("contentX").toReal(), 0.0);
    // text selection: a drag over the first line selects it, Ctrl+C copies
    {
        // ("Quarterly results": 28 pt Helvetica from x 72 pt, its baseline 110 pt from the top)
        QQuickItem *p = pages().at(0);
        const double pt = p->width() / 612;
        const QPointF a = p->mapToScene({76 * pt, 100 * pt}), b = p->mapToScene({250 * pt, 102 * pt});
        QTest::mousePress(&h.view, Qt::LeftButton, {}, a.toPoint());
        for (int i = 1; i <= 6; ++i)
            QTest::mouseMove(&h.view, (a + (b - a) * (i / 6.0)).toPoint());
        QTest::mouseRelease(&h.view, Qt::LeftButton, {}, b.toPoint());
        QTRY_VERIFY2_WITH_TIMEOUT(v->property("selText").toString().contains("Quarterly"), qPrintable(v->property("selText").toString()), 4000);
        QVERIFY(itemsNamed(h.view.contentItem(), "documentCopy").value(0)->isVisible());
    }

    // the comment tool (C): a box dragged on page 1
    h.key(Qt::Key_C);
    QCOMPARE(v->property("tool").toString(), QString("comment"));
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "documentHint").value(0)->height(), 30.0);
    QTest::qWait(100);
    QQuickItem *p1 = pages().at(0);
    const QPointF from = p1->mapToScene({p1->width() * 0.10, p1->height() * 0.30}), to = p1->mapToScene({p1->width() * 0.60, p1->height() * 0.42});
    QTest::mousePress(&h.view, Qt::LeftButton, {}, from.toPoint());
    for (int i = 1; i <= 8; ++i)
        QTest::mouseMove(&h.view, (from + (to - from) * (i / 8.0)).toPoint());
    QTest::mouseRelease(&h.view, Qt::LeftButton, {}, to.toPoint());
    QQuickItem *composer = itemsNamed(h.view.contentItem(), "documentComposer").value(0);
    QTRY_VERIFY(composer->property("open").toBool());
    QCOMPARE(itemsNamed(composer, "canvasComposerLabel").value(0)->property("text").toString(), QString("Part of page 1"));
    QCOMPARE(itemsNamed(composer, "canvasComposerTo").value(0)->property("text").toString(), QString("to Plan the launch"));
    QTRY_VERIFY(itemsNamed(composer, "canvasComposerInput").value(0)->hasActiveFocus());
    h.type("Cut this table");
    h.shot("document-comment-box");
    // the first send fails: why, and the same client id on the retry
    host.failStatus = 500;
    host.failError = "the server stumbled";
    h.key(Qt::Key_Return);
    QTRY_VERIFY(v->property("commentError").toString().startsWith("Not sent:"));
    host.failStatus = 0;
    h.click(itemsNamed(composer, "canvasComposerSend").value(0));
    QTRY_COMPARE(host.count("POST", "/threads/th_user/messages"), 2);
    const auto posts = host.changes();
    const QJsonObject first = posts.at(posts.size() - 2).body, second = posts.last().body;
    QCOMPARE(second.value("text").toString(),
             QString("Feedback on report.docx, page 1, the part 10% from the left, 30% from the top, 50% wide, 12% high "
                     "(`sbdoc text '/work/.attachments/ab12cd34ef56/report.docx' --pages 1 --box 0.10,0.30,0.50,0.12`):\n\nCut this table"));
    QVERIFY(second.value("client_id").toString().startsWith("dc-"));
    QCOMPARE(second.value("client_id").toString(), first.value("client_id").toString());
    QCOMPARE(second.value("grant").toObject().value("push").toBool(), false);
    QCOMPARE(second.value("grant").toObject().value("pr").toBool(), false);
    QTRY_VERIFY(!composer->property("open").toBool()); // ("Sent", then it goes)
    auto pins = [&] {
        QStringList out;
        for (QQuickItem *pin : itemsNamed(h.view.contentItem(), "documentPin"))
            if (pin->isVisible())
                out << pin->property("n").toString();
        return out;
    };
    QTRY_COMPARE(pins(), QStringList{"1"});

    // a click on page 2: a comment on the page; a new client id
    // (a page is taller than the view: its top is clicked, once it's in view)
    auto clickPage = [&](int i) {
        QMetaObject::invokeMethod(v, "goTo", Q_ARG(QVariant, i));
        QTest::qWait(50);
        QQuickItem *p = pages().at(i);
        const QPoint at = p->mapToScene({p->width() / 2, 160}).toPoint();
        QTest::mouseMove(&h.view, at);
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    };
    clickPage(1);
    QTRY_VERIFY(composer->property("open").toBool());
    QCOMPARE(itemsNamed(composer, "canvasComposerLabel").value(0)->property("text").toString(), QString("Page 2"));
    QTRY_VERIFY(itemsNamed(composer, "canvasComposerInput").value(0)->hasActiveFocus());
    h.type("Say what grew");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/th_user/messages"), 3);
    const QJsonObject third = host.changes().last().body;
    QCOMPARE(third.value("text").toString(), QString("Feedback on report.docx, page 2 (`sbdoc text '/work/.attachments/ab12cd34ef56/report.docx' --pages 2`):\n\nSay what grew"));
    QVERIFY(third.value("client_id").toString() != second.value("client_id").toString());
    QTRY_VERIFY(!composer->property("open").toBool());
    QTRY_COMPARE(pins(), (QStringList{"1", "1"}));

    // Esc: the pop-up, then the tool, then the viewer; an unsent text stays as a draft pin
    clickPage(2);
    QTRY_VERIFY(composer->property("open").toBool());
    QTRY_VERIFY(itemsNamed(composer, "canvasComposerInput").value(0)->hasActiveFocus());
    h.type("draft");
    QMetaObject::invokeMethod(v, "back");
    QTRY_VERIFY(!composer->property("open").toBool());
    QTRY_COMPARE(pins().size(), 3);
    QMetaObject::invokeMethod(v, "back");
    QCOMPARE(v->property("tool").toString(), QString("select"));
    QMetaObject::invokeMethod(v, "back");
    QVERIFY(!v->property("shown").toBool());

    // an agent's deck: slides, its path, and the comment goes to the agent that made it
    show({{"sha", QString(64, '7')}, {"name", "deck.pptx"}, {"size", 51000}, {"agentFile", true}, {"path", "/work/out/deck.pptx"}, {"from", "th_agent"}, {"thread", "th_user"},
          {"preview", QVariantMap{{"state", "ready"}, {"sha", pdf}, {"pages", 3}, {"unit", "slide"}, {"size", 2000}}}});
    QTRY_COMPARE_WITH_TIMEOUT(v->property("pageCount").toInt(), 3, 8000);
    QCOMPARE(label(), QString("Slide 1 of 3"));
    v->setProperty("tool", "comment");
    QTRY_COMPARE(pages().size(), 3);
    clickPage(0);
    QTRY_VERIFY(composer->property("open").toBool());
    QCOMPARE(itemsNamed(composer, "canvasComposerTo").value(0)->property("text").toString(), QString("to Write the report"));
    QTRY_VERIFY(itemsNamed(composer, "canvasComposerInput").value(0)->hasActiveFocus());
    h.type("Bigger title");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(host.count("POST", "/threads/th_agent/messages"), 1);
    QCOMPARE(host.changes().last().body.value("text").toString(),
             QString("Feedback on deck.pptx, slide 1 (`sbdoc text '/work/out/deck.pptx' --pages 1`):\n\nBigger title"));
    // its pins are its own (the report's stay with the report)
    QTRY_COMPARE(pins(), QStringList{"1"});
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The whole window: a document card in the chat opens the page viewer over the window (through
// the transcript, the pane and Main), and Esc, Main's shortcut, steps back out of it: the
// comment pop-up (with its field focused), the Comment tool, then the viewer.
void SwitchboardTests::documentViewerOpensFromTheChat() {
    TempCache cache;
    const QString pdf(64, 'e');
    const QByteArray bytes = tinyPdf({QSizeF(612, 792), QSizeF(612, 792)});
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/blobs/" + pdf)
            return false;
        body = bytes;
        return true;
    };
    mw.backend.m_chat.apply(ev(2, "user_message", {{"text", "The report"}, {"attachments", QVariantList{QVariantMap{
                                {"sha", QString("ab12cd34ef56") + QString(52, '1')}, {"name", "report.docx"}, {"mime", "application/zip"}, {"size", 24000},
                                {"preview", QVariantMap{{"state", "ready"}, {"sha", pdf}, {"pages", 2}, {"unit", "page"}, {"size", bytes.size()}}}}}}}));
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    QQuickItem *card = nullptr; // (a delegate of the chat's list: found by the visual tree)
    QTRY_VERIFY_WITH_TIMEOUT((card = itemsNamed(w->contentItem(), "documentCard").value(0)) && card->property("phase").toString() == "ready", 8000);
    QTRY_VERIFY(card->isVisible() && card->mapToScene(QPointF(0, card->height())).y() <= w->height());
    QObject *viewer = w->findChild<QObject *>("documentViewer");
    QVERIFY(viewer && !viewer->property("shown").toBool());
    const QPoint at = card->mapToScene(QPointF(card->width() / 2, 40)).toPoint();
    QTest::mouseMove(w, at);
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QTRY_VERIFY(viewer->property("shown").toBool());
    QTRY_COMPARE_WITH_TIMEOUT(viewer->property("pageCount").toInt(), 2, 8000);
    const QVariant doc = viewer->property("doc");
    QCOMPARE((doc.metaType() == QMetaType::fromType<QJSValue>() ? doc.value<QJSValue>().toVariant().toMap() : doc.toMap()).value("thread").toString(), QString("main"));
    mw.shot(w, "document-viewer");
    // the Comment tool, a page comment's pop-up, a word typed in it
    QTest::keyClick(w, Qt::Key_C);
    QTRY_COMPARE(viewer->property("tool").toString(), QString("comment"));
    QTest::qWait(300);
    QQuickItem *page = itemsNamed(w->contentItem(), "documentPage").value(0);
    QVERIFY(page);
    const QPoint on = page->mapToScene(QPointF(page->width() / 2, 160)).toPoint();
    QTest::mouseMove(w, on);
    QTest::mouseClick(w, Qt::LeftButton, {}, on);
    QQuickItem *composer = itemsNamed(w->contentItem(), "documentComposer").value(0);
    QTRY_VERIFY(composer->property("open").toBool());
    QQuickItem *input = itemsNamed(composer, "canvasComposerInput").value(0);
    QTRY_VERIFY(input->hasActiveFocus());
    itemsNamed(composer, "canvasComposerSend").value(0)->forceActiveFocus();
    QVERIFY(!input->hasActiveFocus());
    QTest::mouseClick(w, Qt::LeftButton, {}, input->mapToScene(QPointF(input->width() - 4, input->height() / 2)).toPoint());
    QVERIFY(input->hasActiveFocus()); // (clicked at its right edge)
    mw.type(w, "hm");
    QCOMPARE(itemsNamed(composer, "canvasComposerTo").value(0)->property("text").toString(), QString("to Main chat"));
    // Esc, Esc, Esc
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!composer->property("open").toBool());
    QVERIFY(viewer->property("shown").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(viewer->property("tool").toString(), QString("select"));
    QVERIFY(viewer->property("shown").toBool());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("shown").toBool());
    QCOMPARE(mw.host.count("POST", "/threads/main/messages"), 0); // (nothing was sent)
    // Operator's documents (viewOnly): the pages, without the Comment tool or its key
    QVariantMap only = doc.metaType() == QMetaType::fromType<QJSValue>() ? doc.value<QJSValue>().toVariant().toMap() : doc.toMap();
    only["viewOnly"] = true;
    QMetaObject::invokeMethod(viewer, "show", Q_ARG(QVariant, only));
    QTRY_VERIFY(viewer->property("shown").toBool());
    QTest::keyClick(w, Qt::Key_C);
    QCOMPARE(viewer->property("tool").toString(), QString("select"));
    QVERIFY(!w->findChild<QQuickItem *>("documentCommentTool")->isVisible());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("shown").toBool());
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
    const QStringList docWarnings = mw.warnings.filter(QRegularExpression("Document(Card|Viewer)\\.qml"));
    QVERIFY2(docWarnings.isEmpty(), qPrintable(docWarnings.join("\n")));
}

// The viewer with no pages to show: the server's reason, or the PDF that won't open.
void SwitchboardTests::documentViewerFailureStates() {
    TempCache cache;
    MockGitHost host;
    serveBlobs(host, {{QString(64, 'c'), "garbage"}});
    AppHarness h(host.url(), "dark", 900, 700);
    QVERIFY2(h.load("Item { DocumentViewer { objectName: \"viewer\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *v = h.find("viewer");
    auto state = [&] {
        QQuickItem *t = itemsNamed(h.view.contentItem(), "documentViewerState").value(0);
        return t && t->isVisible() ? t->property("text").toString() : QString();
    };
    QMetaObject::invokeMethod(v, "show", Q_ARG(QVariant, QVariant(QVariantMap{{"sha", QString(64, '1')}, {"name", "x.pdf"},
                                                                            {"preview", QVariantMap{{"state", "ready"}, {"sha", QString(64, 'c')}, {"unit", "page"}}}})));
    QTRY_COMPARE_WITH_TIMEOUT(state(), QString("No preview: this PDF can't be opened"), 8000);
    QMetaObject::invokeMethod(v, "show", Q_ARG(QVariant, QVariant(QVariantMap{{"sha", QString(64, '2')}, {"name", "y.docx"},
                                                                            {"preview", QVariantMap{{"state", "failed"}, {"error", "it took too long"}, {"unit", "page"}}}})));
    QTRY_COMPARE(state(), QString("No preview: it took too long"));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}
