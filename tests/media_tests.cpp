#include "switchboard_tests.h"
#include "../src/downloads.h"

// A chat's picture downloads under its own name (it may come from an agent) made safe as an
// artifact's title is, keeping its extension when it is the picture's type, else adding it.
void SwitchboardTests::pictureFileNames() {
    QCOMPARE(Backend::pictureFileName("screenshot.png", "image/png"), QString("screenshot.png"));
    QCOMPARE(Backend::pictureFileName("Photo 12.JPG", "image/jpeg"), QString("Photo 12.JPG"));
    QCOMPARE(Backend::pictureFileName("scan.jpeg", "image/jpeg"), QString("scan.jpeg"));
    QCOMPARE(Backend::pictureFileName("pasted", "image/png"), QString("pasted.png"));
    QCOMPARE(Backend::pictureFileName("v1.2", "image/webp"), QString("v1.2.webp")); // (".2" is no type)
    QCOMPARE(Backend::pictureFileName("evil.html", "image/png"), QString("evil.html.png"));
    QCOMPARE(Backend::pictureFileName("shot.png", "image/jpeg"), QString("shot.png.jpg")); // (the type it is)
    QCOMPARE(Backend::pictureFileName("../../etc/x.png", "image/png"), QString("etc x.png"));
    QCOMPARE(Backend::pictureFileName("..", "image/gif"), QString("image.gif"));
    QCOMPARE(Backend::pictureFileName("", "image/bmp"), QString("image.bmp"));
    QCOMPARE(Backend::pictureFileName("a/b\\c:d.png", "image/png; charset=binary"), QString("a b c d.png"));
    QCOMPARE(Backend::pictureFileName("CON.png", "image/png"), QString("CON_.png"));
    QCOMPARE(Backend::pictureFileName("x.png", "application/octet-stream"), QString("x.png"));
    QCOMPARE(Backend::pictureFileName("x.exe", ""), QString("x.exe.bin"));
    QCOMPARE(Backend::pictureFileName(QString(300, 'x') + ".png", "image/png"), QString(200, 'x') + ".png");
    // marks that turn the text's direction around are dropped: U+202E would show "gnp.exe"
    // as "exe.png", so a name reads as what it is (and a PNG is still a .png)
    QCOMPARE(Backend::pictureFileName(QString("photo") + QChar(0x202E) + "gnp.exe", "image/png"), QString("photognp.exe.png"));
    QCOMPARE(Backend::pictureFileName(QString(QChar(0x2066)) + "a" + QChar(0x2069) + QChar(0x200F) + ".png", "image/png"), QString("a.png"));
    QCOMPARE(Backend::artifactFileName(QString("notes") + QChar(0x202E) + "txt.sh", ""), QString("notestxt.sh"));
    // Windows' device names, whatever follows a dot
    QCOMPARE(Backend::pictureFileName("CON.html", "image/png"), QString("CON_.html.png"));
    QCOMPARE(Backend::pictureFileName("nul.tar.png", "image/png"), QString("nul_.tar.png"));
    QCOMPARE(Backend::pictureFileName("COM1 .png", "image/png"), QString("COM1_.png"));
    QCOMPARE(Backend::pictureFileName("console.png", "image/png"), QString("console.png"));
    QCOMPARE(Backend::artifactFileName("LPT1.notes", "md"), QString("LPT1_.notes.md"));
    // (the artifact rule is unchanged by the picture's: "artifact" when nothing is left)
    QCOMPARE(Backend::artifactFileName("..", "md"), QString("artifact.md"));
    QCOMPARE(Backend::artifactFileName("seed.py.", ""), QString("seed.py"));
}

// Download a chat's picture: a Download button shows over a tile on hover (a click on it
// saves, never opens the viewer; a click beside it opens the viewer), and in the viewer for a
// picture on the server (not one still in the composer). The saver opens on the Downloads
// folder with the picture's own name, and saves its original file (the blob's bytes).
void SwitchboardTests::pictureDownloads() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString shaA(64, 'a'), shaB(64, 'b');
    blobs.insert(shaA, pngOf(1600, 1000, QColor("#2f6fdf"), "1"));
    blobs.insert(shaB, pngOf(800, 800, QColor("#d0634b"), "2"));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    QTemporaryDir downloads, dir;
    h.backend.m_downloadDir = downloads.path(); // (never the real Downloads)
    QVERIFY2(h.load(R"(Rectangle {
            id: root
            color: Ui.bg
            property int acted: 0
            function say() { toast.show("Saved kept.png", "Show in folder", () => root.acted++) }
            AttachmentGrid { objectName: "grid"; x: 20; y: 20; alignLeft: true; maxWidth: 560
                items: [{ sha: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", name: "settings page.png", mime: "image/png", w: 1600, h: 1000 },
                        { sha: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", name: "../evil.html", mime: "image/png", w: 800, h: 800 }] }
            Toast { id: toast; objectName: "toast"; z: 250 }
            Lightbox { objectName: "lightbox" }
            ImageSaver { objectName: "saver" }
        })"), qPrintable(h.warnings.join("\n")));
    QObject *grid = h.find("grid"), *box = h.find("lightbox"), *saver = h.find("saver");
    QVERIFY(grid && box && saver);
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + shaB) > 0, 3000);
    auto tiles = itemsNamed(qobject_cast<QQuickItem *>(grid), "attachmentTile");
    QCOMPARE(tiles.size(), 2);
    const QList<QQuickItem *> buttons{itemsNamed(tiles[0], "attachmentDownload").value(0), itemsNamed(tiles[1], "attachmentDownload").value(0)};
    QVERIFY(buttons[0] && buttons[1]);
    QSignalSpy opened(grid, SIGNAL(openImage(QVariant,int)));
    QSignalSpy saved(grid, SIGNAL(saveImage(QVariant)));
    auto shaOf = [](const QVariant &v) { // (a JS object, or a map)
        const QVariant m = v.userType() == qMetaTypeId<QJSValue>() ? v.value<QJSValue>().toVariant() : v;
        return m.toMap().value("sha").toString();
    };

    // hidden until the pointer is over the tile, then in its top-right corner
    QTest::mouseMove(&h.view, QPoint(900, 700));
    QTRY_COMPARE(buttons[1]->property("opacity").toReal(), 0.0);
    const QPoint mid = tiles[1]->mapToScene({tiles[1]->width() / 2, tiles[1]->height() / 2}).toPoint();
    QTest::mouseMove(&h.view, mid);
    QTRY_COMPARE(buttons[1]->property("opacity").toReal(), 1.0);
    QCOMPARE(buttons[0]->property("opacity").toReal(), 0.0); // (only the tile under the pointer)
    const QPointF corner = buttons[1]->mapToScene({buttons[1]->width(), 0});
    const QPointF tileCorner = tiles[1]->mapToScene({tiles[1]->width(), 0});
    QVERIFY(corner.x() <= tileCorner.x() && corner.x() >= tileCorner.x() - 10 && corner.y() >= tileCorner.y());
    h.shot("picture-download-hover");
    // a click on it saves that picture, and doesn't open the viewer
    h.click(buttons[1]);
    QTRY_COMPARE(saved.count(), 1);
    QTest::qWait(400);
    QCOMPARE(opened.count(), 0);
    QCOMPARE(shaOf(saved.at(0).at(0)), shaB);
    // a click beside it opens the viewer, and saves nothing
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, mid);
    QTRY_COMPARE(opened.count(), 1);
    QCOMPARE(saved.count(), 1);

    // the saver: Downloads, the picture's own name made safe, a new name beside one there
    auto saveItem = [&](const QVariantMap &item, QQuickItem *from = nullptr) {
        QMetaObject::invokeMethod(saver, "save", Q_ARG(QVariant, QVariant(item)), Q_ARG(QVariant, QVariant::fromValue(from)));
    };
    saveItem(QVariantMap{{"sha", shaB}, {"name", "../evil.html"}, {"mime", "image/png"}});
    QCOMPARE(QUrl(saver->property("selectedFile").toUrl()).toLocalFile(), QDir(downloads.path()).filePath("evil.html.png"));
    QCOMPARE(saver->property("defaultSuffix").toString(), QString("png"));
    QCOMPARE(saver->property("title").toString(), QString::fromUtf8("Download \u201cevil.html.png\u201d")); // (the safe name)
    QMetaObject::invokeMethod(saver, "reject");
    QTRY_VERIFY(!saver->property("visible").toBool());
    // a sha is a blob's id, 64 hex digits: anything else (a path, a query) is never asked for
    for (const QString &sha : {QString("../projects"), QString(64, 'a') + "/../x", QString(64, 'a') + "?x=1", QString(63, 'a'), QString(64, 'A')}) {
        saveItem(QVariantMap{{"sha", sha}, {"name", "bad.png"}, {"mime", "image/png"}});
        QCOMPARE(shaOf(saver->property("picture")), shaB); // (still the last one)
        QVERIFY(!saver->property("visible").toBool());
    }
    QVERIFY(QFile(QDir(downloads.path()).filePath("settings page.png")).open(QIODevice::WriteOnly));
    saveItem(QVariantMap{{"sha", shaA}, {"name", "settings page.png"}, {"mime", "image/png"}});
    QCOMPARE(QUrl(saver->property("selectedFile").toUrl()).toLocalFile(), QDir(downloads.path()).filePath("settings page (2).png"));
    QMetaObject::invokeMethod(saver, "reject");
    // accepted: the original file, as the server has it (not the scaled copy shown)
    h.backend.m_downloads->inFront = [] { return true; }; // (the dialog took the window's focus)
    QSignalSpy notice(h.backend.m_downloads, &Downloads::told);
    const QString target = dir.filePath("kept #1.png");
    QMetaObject::invokeMethod(saver, "saveTo", Q_ARG(QVariant, QUrl::fromLocalFile(target).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(notice.count(), 1, 5000);
    QCOMPARE(notice.at(0).at(0).toString(), QString("Saved kept #1.png"));
    QCOMPARE(notice.at(0).at(1).toString(), QString("Show in folder"));
    QFile got(target);
    QVERIFY(got.open(QIODevice::ReadOnly));
    QCOMPARE(got.readAll(), blobs.value(shaA));
    // a picture the server doesn't have: said, and nothing left behind
    saveItem(QVariantMap{{"sha", QString(64, 'c')}, {"name", "gone.png"}, {"mime", "image/png"}});
    QMetaObject::invokeMethod(saver, "reject");
    QMetaObject::invokeMethod(saver, "saveTo", Q_ARG(QVariant, QUrl::fromLocalFile(dir.filePath("gone.png")).toString()));
    QTRY_COMPARE_WITH_TIMEOUT(notice.count(), 2, 5000);
    QCOMPARE(notice.at(1).at(0).toString(), QString("Couldn't download gone.png: No longer on the server"));
    QCOMPARE(notice.at(1).at(1).toString(), QString());
    QVERIFY(!QFile::exists(dir.filePath("gone.png")));

    // the viewer: Download beside the close button, for the picture shown
    QSignalSpy fromViewer(box, SIGNAL(saveImage(QVariant)));
    QVariantList items{QVariantMap{{"sha", shaA}, {"name", "settings page.png"}, {"mime", "image/png"}},
                       QVariantMap{{"sha", shaB}, {"name", "../evil.html"}, {"mime", "image/png"}}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 1));
    QTRY_VERIFY(box->property("visible").toBool());
    QQuickItem *dl = h.showing("lightboxDownload");
    QVERIFY(dl);
    QVERIFY(dl->mapToScene({0, 0}).x() < h.showing("lightboxClose")->mapToScene({0, 0}).x());
    h.shot("picture-download-viewer");
    h.click(dl);
    QTRY_COMPARE(fromViewer.count(), 1);
    QCOMPARE(shaOf(fromViewer.at(0).at(0)), shaB);
    QVERIFY(box->property("shown").toBool()); // (the viewer stays)
    // the save dialog closed (here: not saved): the keys go back to the viewer, which had them
    // (the dialog may be a window of its own: the window manager gives this one the keyboard
    // back when it closes, here the test does)
    auto activate = [&] {
        h.view.requestActivate();
        return QTest::qWaitForWindowActive(&h.view);
    };
    QQuickItem *boxItem = qobject_cast<QQuickItem *>(box);
    QVERIFY(activate());
    QTRY_VERIFY(boxItem->hasActiveFocus());
    saveItem(items[1].toMap(), boxItem);
    QCOMPARE(saver->property("returnFocus").value<QQuickItem *>(), boxItem);
    qobject_cast<QQuickItem *>(grid)->forceActiveFocus(); // (as the dialog takes them)
    QTRY_VERIFY(!boxItem->hasActiveFocus());
    if (saver->property("visible").toBool())
        QMetaObject::invokeMethod(saver, "reject");
    else // (a platform without the dialog: as if dismissed)
        QMetaObject::invokeMethod(saver, "rejected");
    QTRY_VERIFY(!saver->property("visible").toBool());
    QTRY_VERIFY(!saver->property("returnFocus").value<QQuickItem *>());
    QVERIFY(activate());
    QTRY_VERIFY(boxItem->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_Left);
    QCOMPARE(box->property("index").toInt(), 0);
    // the toast shows over the viewer, and a click on it is its own: Show in folder runs,
    // and the viewer under it (whose background closes it) stays
    QObject *toast = h.find("toast");
    QQuickItem *page = h.view.rootObject();
    QVERIFY(toast);
    QVERIFY(toast->property("z").toReal() > box->property("z").toReal());
    QMetaObject::invokeMethod(page, "say");
    QTRY_VERIFY(toast->property("shown").toBool());
    QTest::qWait(450); // (risen into place)
    QQuickItem *action = h.showing("toastAction");
    QVERIFY(action);
    h.click(action);
    QTRY_COMPARE(page->property("acted").toInt(), 1);
    QTest::qWait(400);
    QVERIFY2(box->property("shown").toBool(), "a click on the toast's action closed the viewer under it");
    QMetaObject::invokeMethod(page, "say");
    QTRY_VERIFY(toast->property("shown").toBool());
    QTest::qWait(450);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, qobject_cast<QQuickItem *>(toast)->mapToScene({8, 6}).toPoint());
    QTest::qWait(400);
    QVERIFY2(box->property("shown").toBool(), "a click on the toast closed the viewer under it");
    QCOMPARE(page->property("acted").toInt(), 1);
    toast->setProperty("shown", false);
    // a picture still in the composer (a url, not on the server): nothing to download
    const QVariantList waiting{QVariantMap{{"url", "file:///tmp/x.png"}, {"name", "x.png"}}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, waiting), Q_ARG(QVariant, 0));
    QVERIFY(!h.showing("lightboxDownload"));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// A chat's video before it plays: its poster (the media event's picture of an early frame)
// fills the player, nothing of the video itself is fetched (the contract's "Video waits for a
// tap"), and the bar has Download and Enlarge. Download asks the saver for the file, under
// its own name made safe, as a video; Enlarge hands the video to the viewer, which shows it as
// a player filling the window (never as a picture: the video's bytes aren't loaded as one),
// with Download beside its close button and F for fullscreen. Without a poster it is black.
void SwitchboardTests::videoPlayerPosterDownloadEnlarge() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString vid(64, 'd'), poster(64, 'e');
    blobs.insert(vid, QByteArray("not fetched before a tap"));
    blobs.insert(poster, pngOf(1280, 800, QColor("#2f6fdf"), "frame"));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    QTemporaryDir downloads;
    h.backend.m_downloadDir = downloads.path(); // (never the real Downloads)
    QVERIFY2(h.load(R"(Rectangle {
            id: root
            color: Ui.bg
            AttachmentGrid { objectName: "grid"; x: 20; y: 20; alignLeft: true; maxWidth: 560; labelled: true
                items: [{ sha: "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd", name: "../flow.mp4", mime: "video/mp4", caption: "The drawer opens",
                          poster: { sha: "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", w: 1280, h: 800 } }] }
            VideoPlayer { objectName: "plain"; x: 20; y: 420; sha: "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd"; name: "plain.mp4" }
            VideoPlayer { objectName: "gone"; x: 600; y: 420; maxWidth: 300; sha: "9999999999999999999999999999999999999999999999999999999999999999"; name: "gone.mp4" }
            Lightbox { objectName: "lightbox" }
            ImageSaver { objectName: "saver" }
        })"), qPrintable(h.warnings.join("\n")));
    QObject *grid = h.find("grid"), *box = h.find("lightbox"), *saver = h.find("saver");
    QVERIFY(grid && box && saver);
    // the poster, in the video's shape, and nothing of the video fetched
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + poster) > 0, 3000);
    QQuickItem *gridItem = qobject_cast<QQuickItem *>(grid);
    QQuickItem *shown = nullptr;
    QTRY_VERIFY_WITH_TIMEOUT((shown = itemsNamed(gridItem, "videoPoster").value(0)) && shown->isVisible(), 3000);
    QQuickItem *player = shown->parentItem();
    QCOMPARE(qRound(player->height() * 1280 / player->width()), 800);
    QQuickItem *plain = qobject_cast<QQuickItem *>(h.find("plain"));
    QVERIFY(!itemsNamed(plain, "videoPoster").value(0)->isVisible()); // (no poster: black)
    // the bar: Download, then Enlarge, with their tooltips, before it plays
    QQuickItem *dl = itemsNamed(player, "videoDownload").value(0), *big = itemsNamed(player, "videoEnlarge").value(0);
    QVERIFY(dl && big && dl->isVisible() && big->isVisible());
    QVERIFY(dl->mapToScene({0, 0}).x() < big->mapToScene({0, 0}).x());
    QCOMPARE(dl->property("tip").toString(), QString("Download"));
    QCOMPARE(big->property("tip").toString(), QString("Enlarge"));
    QVERIFY(!itemsNamed(player, "videoFullscreen").value(0)->isVisible()); // (the viewer's)
    QTest::mouseMove(&h.view, dl->mapToScene({dl->width() / 2, dl->height() / 2}).toPoint());
    h.shot("video-player-poster");
    auto mapOf = [](const QVariant &v) { // (a JS object, or a map)
        return (v.userType() == qMetaTypeId<QJSValue>() ? v.value<QJSValue>().toVariant() : v).toMap();
    };
    QSignalSpy saved(grid, SIGNAL(saveImage(QVariant)));
    QSignalSpy opened(grid, SIGNAL(openImage(QVariant,int)));
    h.click(dl);
    QTRY_COMPARE(saved.count(), 1);
    QCOMPARE(mapOf(saved.at(0).at(0)).value("sha").toString(), vid);
    QCOMPARE(mapOf(saved.at(0).at(0)).value("mime").toString(), QString("video/mp4"));
    QCOMPARE(opened.count(), 0);
    QCOMPARE(host.count("GET", "/blobs/" + vid), 0); // (a click on the bar doesn't start it)
    // the saver: Downloads, the name made safe, as a video
    QMetaObject::invokeMethod(saver, "save", Q_ARG(QVariant, saved.at(0).at(0)), Q_ARG(QVariant, QVariant::fromValue<QQuickItem *>(nullptr)));
    QCOMPARE(QUrl(saver->property("selectedFile").toUrl()).toLocalFile(), QDir(downloads.path()).filePath("flow.mp4"));
    QCOMPARE(saver->property("defaultSuffix").toString(), QString("mp4"));
    QCOMPARE(saver->property("nameFilters").toStringList().value(0), QString("MP4 video (*.mp4)"));
    if (saver->property("visible").toBool())
        QMetaObject::invokeMethod(saver, "reject");
    // Enlarge: the viewer gets the video alone, with its caption and poster
    h.click(big);
    QTRY_COMPARE(opened.count(), 1);
    QVariant list = opened.at(0).at(0);
    if (list.userType() == qMetaTypeId<QJSValue>()) // (a JS array)
        list = list.value<QJSValue>().toVariant();
    QCOMPARE(list.toList().size(), 1);
    const QVariantMap item = mapOf(list.toList().value(0));
    QCOMPARE(item.value("sha").toString(), vid);
    QCOMPARE(item.value("caption").toString(), QString("The drawer opens"));
    QCOMPARE(mapOf(item.value("poster")).value("sha").toString(), poster);
    QCOMPARE(item.value("playing").toBool(), false);
    // the viewer: a player filling it, not a picture; Download beside close; F: fullscreen
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, QVariantList{item}), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("shown").toBool());
    QQuickItem *boxItem = qobject_cast<QQuickItem *>(box);
    QQuickItem *bigPlayer = itemsNamed(boxItem, "lightboxVideo").value(0);
    QVERIFY(bigPlayer);
    QTRY_VERIFY(bigPlayer->property("item").value<QQuickItem *>());
    QQuickItem *large = bigPlayer->property("item").value<QQuickItem *>();
    QVERIFY(large->property("large").toBool());
    QVERIFY(large->width() > 800 && large->height() > 400);
    QTRY_VERIFY_WITH_TIMEOUT(itemsNamed(large, "videoPoster").value(0)->isVisible(), 3000);
    QVERIFY(!itemsNamed(boxItem, "lightboxImage").value(0)->isVisible());
    QVERIFY(!itemsNamed(large, "videoEnlarge").value(0)->isVisible());
    QVERIFY(itemsNamed(large, "videoFullscreen").value(0)->isVisible());
    QVERIFY(h.showing("lightboxDownload"));
    QCOMPARE(host.count("GET", "/blobs/" + vid), 0);
    h.shot("video-lightbox");
    // (the saver's dialog was a window of its own: once it closed, the app's window is made
    // active again, as the window manager does; without one, here, nothing else would, and
    // an item of a window that isn't active has no active focus)
    h.view.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&h.view));
    QTRY_VERIFY(boxItem->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_F);
    QVERIFY(box->property("fullscreen").toBool());
    QTest::keyClick(&h.view, Qt::Key_F);
    QVERIFY(!box->property("fullscreen").toBool());
    // a click on the video is the player's (it starts: the file is fetched), not the backdrop's,
    // and not the chat's player under the viewer (clicked where the two overlap)
    const QPoint over = player->mapToScene({player->width() / 2, player->height() / 2}).toPoint();
    QVERIFY(large->contains(large->mapFromScene(over)));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, over);
    // (fetched, or from the cache an earlier test of the run filled)
    QTRY_VERIFY_WITH_TIMEOUT(!large->property("url").toString().isEmpty(), 3000);
    QVERIFY(large->property("wanted").toBool());
    QVERIFY(!player->property("wanted").toBool());
    QVERIFY(!plain->property("wanted").toBool());
    QVERIFY(box->property("shown").toBool());
    // a tap on the backdrop closes it, and doesn't reach what is under it either
    QMetaObject::invokeMethod(box, "hide");
    QTRY_VERIFY(!box->property("visible").toBool());
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, QVariantList{item}), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("shown").toBool());
    QTRY_VERIFY(bigPlayer->property("item").value<QQuickItem *>());
    QTRY_COMPARE(box->property("opacity").toReal(), 1.0); // (faded in: until it shows, clicks go past it)
    const QPoint corner = plain->mapToScene({10, 80}).toPoint(); // (left of the viewer's player, clear of its bars)
    QVERIFY(!bigPlayer->property("item").value<QQuickItem *>()->contains(bigPlayer->property("item").value<QQuickItem *>()->mapFromScene(corner)));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, corner);
    QTRY_VERIFY(!box->property("shown").toBool());
    QVERIFY(!plain->property("wanted").toBool());
    QMetaObject::invokeMethod(box, "hide");
    QTRY_VERIFY(!box->property("visible").toBool());
    QVERIFY(!box->property("fullscreen").toBool());
    // fullscreen is given back as it was when the viewer closes: a window made fullscreen for
    // the video is windowed again, one that was fullscreen before the viewer stays so
    for (const QWindow::Visibility before : {QWindow::Windowed, QWindow::FullScreen}) {
        h.view.setVisibility(before);
        QTRY_COMPARE(h.view.visibility(), before);
        QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, QVariantList{item}), Q_ARG(QVariant, 0));
        h.view.requestActivate(); // (a window whose state just changed may have to be made active again)
        QVERIFY(QTest::qWaitForWindowActive(&h.view));
        QTRY_VERIFY(boxItem->hasActiveFocus());
        if (before != QWindow::FullScreen)
            QTest::keyClick(&h.view, Qt::Key_F);
        QTRY_VERIFY(box->property("fullscreen").toBool());
        QCOMPARE(h.view.visibility(), QWindow::FullScreen);
        QMetaObject::invokeMethod(box, "hide");
        QTRY_COMPARE(h.view.visibility(), before);
        QCOMPARE(box->property("fullscreen").toBool(), before == QWindow::FullScreen);
        QTRY_VERIFY(!box->property("visible").toBool());
    }
    // on a window that was fullscreen already, F (and the bar's button) leave fullscreen
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, QVariantList{item}), Q_ARG(QVariant, 0));
    h.view.requestActivate();
    QVERIFY(QTest::qWaitForWindowActive(&h.view));
    QTRY_VERIFY(boxItem->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_F);
    QTRY_COMPARE(h.view.visibility(), QWindow::Windowed);
    QVERIFY(!box->property("fullscreen").toBool());
    QMetaObject::invokeMethod(box, "hide");
    QTRY_VERIFY(!box->property("visible").toBool());
    QCOMPARE(h.view.visibility(), QWindow::Windowed);
    // Enlarge while the small player is still fetching the file: it doesn't start under the
    // viewer when the file arrives (the viewer's player plays it; never the two at once)
    plain->setProperty("name", QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4"); // (never in the cache)
    QSignalSpy enlarged(plain, SIGNAL(enlargeRequested(QVariant)));
    QMetaObject::invokeMethod(plain, "toggle");
    QVERIFY(plain->property("wanted").toBool() && plain->property("loading").toBool());
    QMetaObject::invokeMethod(plain, "enlarge");
    QCOMPARE(enlarged.count(), 1);
    QVERIFY(mapOf(enlarged.at(0).at(0)).value("playing").toBool()); // (the viewer's goes on with the start)
    QTRY_VERIFY(host.count("GET", "/blobs/" + QString(64, 'd')) > 0);
    QVERIFY(!plain->property("wanted").toBool());
    QVERIFY(!plain->property("playing").toBool());
    // a video that can't be fetched (gone from the server): the app says so and the play
    // button is back for another try, not a spinner for ever
    QQuickItem *gone = qobject_cast<QQuickItem *>(h.find("gone"));
    QVERIFY(gone);
    QSignalSpy toasts(&h.backend, &Backend::toast);
    QMetaObject::invokeMethod(gone, "toggle");
    QVERIFY(gone->property("wanted").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!gone->property("wanted").toBool(), 5000);
    QVERIFY(!gone->property("loading").toBool());
    QVERIFY(gone->property("url").toString().isEmpty());
    QCOMPARE(toasts.count(), 1);
    QVERIFY2(toasts.at(0).at(0).toString().startsWith("Couldn't download the file"), qPrintable(toasts.at(0).at(0).toString()));
    QStringList own;
    for (const QString &x : h.bad())
        if (!x.contains("not fetched")) // (the fake video's bytes)
            own << x;
    QVERIFY2(own.isEmpty(), qPrintable(own.join("\n")));
}

// A chat's picture crosses the wire once: its tile and the viewer on it share the download, and
// the next look (a chat opened again, the app started again) takes it from the cache. One that
// nobody looks at any more stops coming.
void SwitchboardTests::picturesComeOnce() {
    TempCache cache;
    VideoHost host;
    const QByteArray png = pngOf(900, 600, QColor("#2f6fdf"), "a");
    const QString sha = VideoHost::sha(png);
    host.blobs.insert(sha, png);
    const QByteArray qml = "Item {\n Image { objectName: 'tile'; asynchronous: true; sourceSize.width: 300; source: root.src }\n"
                           " Image { objectName: 'viewer'; asynchronous: true; source: root.src }\n"
                           " id: root; property string src: '' }";
    const auto ready = [](AppHarness &h, const char *name) { return h.find(name)->property("status").toInt() == 1; };
    for (int start = 0; start < 2; ++start) {
        AppHarness h(host.url());
        h.backend.m_baseChecked = true;
        QVERIFY2(h.load(qml), qPrintable(h.warnings.join("\n")));
        QObject *root = h.view.rootObject();
        if (start == 0)
            host.blobHold = 100;
        root->setProperty("src", h.backend.pictureUrl(sha));
        if (start == 0) {
            QTRY_VERIFY(host.held);
            root->setProperty("src", ""); // (scrolled away)
            QTRY_VERIFY(h.backend.m_blobJobs.isEmpty());
            root->setProperty("src", h.backend.pictureUrl(sha));
        }
        QTRY_VERIFY(ready(h, "tile") && ready(h, "viewer"));
        QCOMPARE(h.find("tile")->property("implicitWidth").toInt(), 300);
        QCOMPARE(h.find("viewer")->property("implicitWidth").toInt(), 900);
        QCOMPARE(host.count("GET", "/blobs/" + sha), 2); // (the one that stopped, and its rest)
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
    // cut short on the server's own disk: what can be read of it shows, and it stays cached
    const QByteArray half = truncatedJpeg(posterJpeg("Half", QColor("#2f6fdf"), QColor("#d0634b")));
    host.blobs.insert(VideoHost::sha(half), half);
    AppHarness h(host.url());
    h.backend.m_baseChecked = true;
    QVERIFY(h.load(qml));
    h.view.rootObject()->setProperty("src", h.backend.pictureUrl(VideoHost::sha(half)));
    QTRY_VERIFY(ready(h, "tile") && ready(h, "viewer"));
    // not a picture, and not the bytes its name says: both looks at it say so (one after the other
    // here), though the first drops the copy
    const QString broken(64, 'b');
    host.blobs.insert(broken, "not a picture at all");
    host.blobHold = 5;
    QThreadPool *pool = QThreadPool::globalInstance();
    const auto threads = qScopeGuard([pool, n = pool->maxThreadCount()] { pool->setMaxThreadCount(n); });
    pool->setMaxThreadCount(1);
    h.warnings.clear();
    h.view.rootObject()->setProperty("src", h.backend.pictureUrl(broken));
    QTRY_VERIFY(host.held && !h.backend.m_blobJobs.isEmpty() && h.backend.m_blobJobs.cbegin().value()->waiters.size() == 2);
    host.letGo();
    QTRY_COMPARE(h.warnings.size(), 2);
    QCOMPARE(h.warnings.filter("Unsupported image format").size(), 2);
}

// Enlarge once the inline player has the file: the viewer goes on with it handed over (the
// item's localUrl), not fetched again — the sha crosses the wire once.
void SwitchboardTests::videoPlayerEnlargeHandsOverTheFetchedFile() {
    TempCache cache; // (a cold cache: the GET counts below are on the wire)
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString vid(64, 'a');
    QFile clip(FIXTURES "/clip.mp4");
    QVERIFY(clip.open(QIODevice::ReadOnly));
    blobs.insert(vid, clip.readAll());
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    QVERIFY2(h.load(R"(Rectangle {
            id: root
            color: Ui.bg
            VideoPlayer { objectName: "player"; x: 20; y: 20; sha: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"; name: "handover.mp4" }
            Lightbox { objectName: "lightbox" }
        })"), qPrintable(h.warnings.join("\n")));
    QObject *box = h.find("lightbox");
    QQuickItem *player = qobject_cast<QQuickItem *>(h.find("player"));
    QVERIFY(box && player);
    auto mapOf = [](const QVariant &v) { // (a JS object, or a map)
        return (v.userType() == qMetaTypeId<QJSValue>() ? v.value<QJSValue>().toVariant() : v).toMap();
    };
    QSignalSpy enlarged(player, SIGNAL(enlargeRequested(QVariant)));
    // the inline player fetches the file on a tap, and has it
    QMetaObject::invokeMethod(player, "toggle");
    QVERIFY(player->property("wanted").toBool());
    QTRY_VERIFY(player->property("showsFrame").toBool());
    const int fetched = host.count("GET", "/blobs/" + vid);
    QCOMPARE(fetched, 1);
    // Enlarge: the item carries the file's url, and the viewer's player takes it over as its
    // localUrl — the same file, no second fetch of it
    QMetaObject::invokeMethod(player, "enlarge");
    QCOMPARE(enlarged.count(), 1);
    const QVariantMap item = mapOf(enlarged.at(0).at(0));
    QCOMPARE(item.value("localUrl").toString(), player->property("url").toString());
    QVERIFY(!item.value("localUrl").toString().isEmpty());
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, QVariantList{QVariant(item)}), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("shown").toBool());
    QQuickItem *loader = itemsNamed(qobject_cast<QQuickItem *>(box), "lightboxVideo").value(0);
    QVERIFY(loader);
    QTRY_VERIFY(loader->property("item").value<QQuickItem *>());
    QQuickItem *large = loader->property("item").value<QQuickItem *>();
    QTRY_VERIFY_WITH_TIMEOUT(!large->property("url").toString().isEmpty(), 3000);
    QCOMPARE(large->property("localUrl").toString(), player->property("url").toString()); // (handed over)
    QCOMPARE(large->property("url").toString(), player->property("url").toString());
    QCOMPARE(host.count("GET", "/blobs/" + vid), fetched); // (the viewer didn't fetch it again)
    QMetaObject::invokeMethod(box, "hide");
}

// Stepping from one video to the next in the viewer (a group's tiles open it on mixed lists
// that can hold adjacent videos): the one player every video page serves is the next video's
// — its poster back, nothing fetched, wanted or playing of the last. (The review's finding:
// the first video's frames and audio went on under the second's name.)
void SwitchboardTests::lightboxStepsBetweenVideos() {
    TempCache cache; // (a cold cache: the fetches below are counted on the wire)
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString vidA(64, 'e'), vidB(64, 'f'); // (file ids are hex: cacheBlob checks it, and the cache path carries the sha)
    blobs.insert(vidA, QByteArray("video A"));
    blobs.insert(vidB, QByteArray("video B"));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    QVERIFY2(h.load(R"(Rectangle {
            id: root
            color: Ui.bg
            Lightbox { objectName: "lightbox" }
        })"), qPrintable(h.warnings.join("\n")));
    QObject *box = h.find("lightbox");
    QVERIFY(box);
    QQuickItem *boxItem = qobject_cast<QQuickItem *>(box);
    const QVariantMap itemA{{"sha", vidA}, {"name", "a.mp4"}, {"mime", "video/mp4"}};
    const QVariantMap itemB{{"sha", vidB}, {"name", "b.mp4"}, {"mime", "video/mp4"}};
    const QVariantList items{QVariant(itemA), QVariant(itemB)};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("shown").toBool());
    QQuickItem *loader = itemsNamed(boxItem, "lightboxVideo").value(0);
    QVERIFY(loader);
    QTRY_VERIFY(loader->property("item").value<QQuickItem *>());
    QQuickItem *player = loader->property("item").value<QQuickItem *>();
    QCOMPARE(player->property("sha").toString(), vidA);
    QTRY_COMPARE(box->property("opacity").toReal(), 1.0); // (faded in: until it shows, clicks go past it)
    // play the first: its file is fetched (the cache path carries the sha)
    const QPoint mid = player->mapToScene({player->width() / 2, player->height() / 2}).toPoint();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, mid);
    QTRY_VERIFY_WITH_TIMEOUT(player->property("url").toString().contains(vidA), 3000);
    QVERIFY(player->property("wanted").toBool());
    // step to the next: the same player, now the next video's — nothing of the first left
    QMetaObject::invokeMethod(box, "next");
    QCOMPARE(box->property("index").toInt(), 1);
    QCOMPARE(player->property("sha").toString(), vidB);
    QCOMPARE(player->property("url").toString(), QString());
    QVERIFY(!player->property("wanted").toBool());
    QVERIFY(!player->property("playing").toBool());
    QVERIFY(!player->property("showsFrame").toBool()); // (the next one's poster is back, not the last's frames)
    // play the next: it is its own file that arrives
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, mid);
    QTRY_VERIFY_WITH_TIMEOUT(player->property("url").toString().contains(vidB), 3000);
    QTRY_VERIFY(host.count("GET", "/blobs/" + vidB) > 0);
    // and back: the first video again, fresh (a tap fetches it, from the cache this time)
    QMetaObject::invokeMethod(box, "prev");
    QCOMPARE(player->property("sha").toString(), vidA);
    QCOMPARE(player->property("url").toString(), QString());
    QVERIFY(!player->property("playing").toBool());
    QMetaObject::invokeMethod(box, "hide");
}

// A run of the agent's media as one block of tiles (MediaGroup): the cap and its "+N" tile
// (the viewer opens on the first hidden one), a tile's click on the one tapped, a video's
// poster with its play disc, the film icon when the server made none or the poster wouldn't
// load, Download on hover — and not over a picture that wouldn't load.
void SwitchboardTests::mediaGroupTiles() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString shaA(64, 'a'), shaB(64, 'b'), shaV(64, 'e'), shaV2(64, 'f'), shaV3(64, '0'), shaP(64, 'c');
    blobs.insert(shaA, pngOf(800, 800, QColor("#2f6fdf"), "a"));
    blobs.insert(shaB, pngOf(800, 800, QColor("#d0634b"), "b"));
    blobs.insert(shaV, QByteArray("video one"));
    blobs.insert(shaV2, QByteArray("video two"));
    blobs.insert(shaV3, QByteArray("video three"));
    blobs.insert(shaP, pngOf(1280, 800, QColor("#3faf6f"), "p"));
    serveBlobs(host, blobs); // (shas 64 'z' and 'd' are never served: a picture, and a poster, that wouldn't load)
    AppHarness h(host.url(), "dark", 1000, 760);
    QTemporaryDir downloads;
    h.backend.m_downloadDir = downloads.path(); // (never the real Downloads)
    auto img = [](const QString &sha, const QString &name) {
        return QString("{ sha: \"%1\", name: \"%2\", mime: \"image/png\", w: 800, h: 800 }").arg(sha, name);
    };
    QVERIFY2(h.load(("Rectangle {\n"
                     "    id: root\n"
                     "    color: Ui.bg\n"
                     "    MediaGroup { objectName: \"group\"; x: 20; y: 20\n"
                     "        items: [" + img(QString(64, 'a'), "a.png") + ",\n"
                     "                  " + img(QString(64, 'b'), "b.png") + ",\n"
                     "                  " + img(QString(64, 'a'), "c.png") + ",\n"
                     "                  { sha: \"" + QString(64, 'e') + "\", name: \"clip1.mp4\", mime: \"video/mp4\" },\n"
                     "                  { sha: \"" + QString(64, 'f') + "\", name: \"clip2.mp4\", mime: \"video/mp4\", poster: { sha: \"" + QString(64, 'c') + "\", w: 1280, h: 800 } },\n"
                     "                  { sha: \"" + QString(64, '0') + "\", name: \"clip3.mp4\", mime: \"video/mp4\", poster: { sha: \"" + QString(64, 'd') + "\", w: 1280, h: 800 } },\n"
                     "                  " + img(QString(64, 'z'), "broken.png") + ",\n"
                     "                  " + img(QString(64, 'a'), "e.png") + ",\n"
                     "                  " + img(QString(64, 'a'), "f.png") + ",\n"
                     "                  " + img(QString(64, 'a'), "g.png") + "] }\n"
                     "    ImageSaver { objectName: \"saver\" }\n"
                     "}").toUtf8().constData()), qPrintable(h.warnings.join("\n")));
    QObject *group = h.find("group"), *saver = h.find("saver");
    QVERIFY(group && saver);
    QQuickItem *groupItem = qobject_cast<QQuickItem *>(group);
    QSignalSpy opened(group, SIGNAL(openImage(QVariant,int)));
    QSignalSpy saved(group, SIGNAL(saveImage(QVariant)));
    auto tiles = itemsNamed(groupItem, "mediaGroupTile");
    QCOMPARE(tiles.size(), 8); // (the cap: two of the ten are behind the "+N")
    QQuickItem *more = itemsNamed(groupItem, "mediaGroupMore").value(0);
    QVERIFY(more && more->isVisible());
    // a video with no poster: the film icon on the surface, no disc, nothing fetched
    QQuickItem *film3 = itemsNamed(tiles[3], "mediaGroupFilm").value(0);
    QVERIFY(film3 && film3->isVisible());
    QVERIFY(!itemsNamed(tiles[3], "mediaGroupDisc").value(0)->isVisible());
    QCOMPARE(host.count("GET", "/blobs/" + shaV), 0);
    // a video whose poster loads: the poster and its play disc, no film icon
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + shaP) > 0, 3000);
    QQuickItem *disc4 = itemsNamed(tiles[4], "mediaGroupDisc").value(0);
    QVERIFY(disc4 && disc4->isVisible());
    QVERIFY(!itemsNamed(tiles[4], "mediaGroupFilm").value(0)->isVisible());
    // a video whose poster wouldn't load: the film icon stands in once it has, no disc
    QTRY_VERIFY(itemsNamed(tiles[5], "mediaGroupFilm").value(0)->isVisible());
    QVERIFY(!itemsNamed(tiles[5], "mediaGroupDisc").value(0)->isVisible());
    // a picture that wouldn't load has no Download corner (as the message grid's); a loaded one does
    QTRY_VERIFY_WITH_TIMEOUT(itemsNamed(tiles[6], "mediaGroupDownload").value(0)->property("visible").toBool() == false, 3000);
    QVERIFY(itemsNamed(tiles[0], "mediaGroupDownload").value(0)->property("visible").toBool());
    // a tile's click opens the viewer on the one tapped; "+N" on the first hidden one
    h.click(tiles[0]);
    QTRY_COMPARE(opened.count(), 1);
    QCOMPARE(opened.at(0).at(1).toInt(), 0);
    h.click(tiles[4]);
    QTRY_COMPARE(opened.count(), 2);
    QCOMPARE(opened.at(1).at(1).toInt(), 4);
    h.click(more);
    QTRY_COMPARE(opened.count(), 3);
    QCOMPARE(opened.at(2).at(1).toInt(), 8); // (the cap: the first hidden item)
    // Download on hover saves that tile's file, and doesn't open the viewer
    QTest::mouseMove(&h.view, QPoint(900, 700));
    const QPoint mid1 = tiles[1]->mapToScene({tiles[1]->width() / 2, tiles[1]->height() / 2}).toPoint();
    QTest::mouseMove(&h.view, mid1);
    QQuickItem *dl1 = itemsNamed(tiles[1], "mediaGroupDownload").value(0);
    QTRY_COMPARE(dl1->property("opacity").toReal(), 1.0);
    h.click(dl1);
    QTRY_COMPARE(saved.count(), 1);
    QTest::qWait(400);
    QCOMPARE(opened.count(), 3); // (the Download's click opened nothing)
    const QVariantMap item = saved.at(0).at(0).userType() == qMetaTypeId<QJSValue>()
                                 ? saved.at(0).at(0).value<QJSValue>().toVariant().toMap()
                                 : saved.at(0).at(0).toMap();
    QCOMPARE(item.value("sha").toString(), shaB);
    QCOMPARE(item.value("name").toString(), QString("b.png"));
    // the tiles are square, as wide as the design's
    QCOMPARE(qRound(tiles[0]->width()), 148);
    QCOMPARE(qRound(tiles[0]->height()), 148);
    h.shot("media-group-tiles");
}

// A poster is decoded strictly: Qt's JPEG reader "reads" a cut-off or scrambled file (grey or
// smeared below the damage), the strict decoder refuses it; a good JPEG or PNG still reads.
void SwitchboardTests::posterDecodeIsStrict() {
    const QByteArray good = posterJpeg("Checkout", QColor("#1d3b8f"), QColor("#127a8a"));
    auto decode = [](const QByteArray &bytes, QSize want = {}) {
        QBuffer in;
        in.setData(bytes);
        in.open(QIODevice::ReadOnly);
        return decodeStrict(&in, want);
    };
    auto lenient = [](const QByteArray &bytes) { return QImage::fromData(bytes); };
    QCOMPARE(decode(good).size(), QSize(1280, 720));
    QCOMPARE(decode(good, QSize(640, 0)).size(), QSize(640, 360));
    QCOMPARE(decode(pngOf(320, 200, QColor("#3faf6f"), "p")).size(), QSize(320, 200));
    // a height asked for is a limit too (a full-page screenshot), and nothing is made larger
    const QByteArray tall = pngOf(400, 6000, QColor("#3faf6f"), "p");
    QCOMPARE(decode(tall, QSize(1600, 1200)).size(), QSize(80, 1200));
    QCOMPARE(decode(tall, QSize(1600, 0)).size(), QSize(400, 6000));
    QCOMPARE(decode(good, QSize(640, 1200)).size(), QSize(640, 360));
    QCOMPARE(decode(good, QSize(1600, 1200)).size(), QSize(1280, 720));
    for (const QByteArray &bad : {truncatedJpeg(good), scrambledJpeg(good)}) {
        QVERIFY(!lenient(bad).isNull()); // (what QML's own loader would show)
        QVERIFY(decode(bad).isNull());
        QVERIFY(decode(bad, QSize(640, 0)).isNull());
    }
    QVERIFY(decode(pngOf(320, 200, QColor("#3faf6f"), "p").left(400)).isNull());
    QVERIFY(decode("not a picture").isNull());
    QVERIFY(!decode(good).isNull()); // (a damaged one before leaves nothing behind)
}

// A video whose poster is damaged shows the fallback, never the garbage: the card and a
// group's tile the film icon (no disc on the tile), the in-place player black; a good one shows.
void SwitchboardTests::damagedPostersShowTheFallback() {
    TempCache cache; // (a cold cache: every poster comes from the wire)
    MockGitHost host;
    const QByteArray good = posterJpeg("Checkout", QColor("#1d3b8f"), QColor("#127a8a"));
    const QByteArray cut = truncatedJpeg(posterJpeg("Onboarding", QColor("#6b2a8f"), QColor("#c0507a")));
    const QByteArray scrambled = scrambledJpeg(posterJpeg("Search", QColor("#2a6b3a"), QColor("#8fa83a")));
    auto sha = [](const QByteArray &b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); };
    const QByteArray fresh = posterJpeg("Settings", QColor("#8f5a1d"), QColor("#8a7a12"));
    const QString pGood = sha(good), pCut = sha(cut), pScrambled = sha(scrambled), pStale = sha(fresh);
    const QString v1(64, '7'), v2(64, '8'), v3(64, '9');
    serveBlobs(host, {{pGood, good}, {pCut, cut}, {pScrambled, scrambled}, {pStale, fresh}});
    // a good poster whose cached copy was damaged on its way (its bytes aren't its sha's)
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments";
    QVERIFY(QDir().mkpath(dir));
    QFile stale(dir + "/" + pStale + "-poster");
    QVERIFY(stale.open(QIODevice::WriteOnly) && stale.write(truncatedJpeg(fresh)) > 0);
    stale.close();
    AppHarness h(host.url(), "dark", 1000, 660);
    auto man = [](const QString &poster) { return QString("({ sbvideo: 1, duration: 84.2, width: 1280, height: 720, poster: { sha: \"%1\", w: 1280, h: 720 } })").arg(poster); };
    auto vid = [](const QString &s, const QString &name, const QString &poster) {
        return QString("{ sha: \"%1\", name: \"%2\", mime: \"video/mp4\", poster: { sha: \"%3\", w: 1280, h: 720 } }").arg(s, name, poster);
    };
    QVERIFY2(h.load(("Rectangle {\n"
                     "    color: Ui.bg\n"
                     "    VideoCard { objectName: \"goodCard\"; x: 20; y: 20; maxWidth: 460; title: \"Checkout flow\"; man: " + man(pGood) + " }\n"
                     "    VideoCard { objectName: \"cutCard\"; x: 520; y: 20; maxWidth: 460; title: \"Onboarding walkthrough\"; man: " + man(pCut) + " }\n"
                     "    VideoCard { objectName: \"staleCard\"; x: 1020; y: 20; maxWidth: 460; title: \"Settings tour\"; man: " + man(pStale) + " }\n"
                     "    MediaGroup { objectName: \"group\"; x: 20; y: 360\n"
                     "        items: [" + vid(v1, "checkout.mp4", pGood) + ", " + vid(v2, "onboarding.mp4", pCut) + ", " + vid(v3, "search.mp4", pScrambled) + "] }\n"
                     "    VideoPlayer { objectName: \"player\"; x: 520; y: 360; maxWidth: 460; sha: \"" + v3 + "\"; name: \"search.mp4\"; poster: ({ sha: \"" + pScrambled + "\", w: 1280, h: 720 }) }\n"
                     "}").toUtf8().constData()), qPrintable(h.warnings.join("\n")));
    QQuickItem *goodCard = qobject_cast<QQuickItem *>(h.find("goodCard")), *cutCard = qobject_cast<QQuickItem *>(h.find("cutCard"));
    QQuickItem *group = qobject_cast<QQuickItem *>(h.find("group")), *player = qobject_cast<QQuickItem *>(h.find("player"));
    QVERIFY(goodCard && cutCard && group && player);
    for (const QString &p : {pGood, pCut, pScrambled})
        QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + p) > 0, 3000);
    auto status = [](QQuickItem *in) { return itemsNamed(in, "videoCardPoster").value(0)->property("status").toInt(); };
    constexpr int ready = 1, error = 3; // (QQuickImageBase::Status)
    QTRY_COMPARE_WITH_TIMEOUT(status(goodCard), ready, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(status(cutCard), error, 3000);
    QTRY_COMPARE_WITH_TIMEOUT(status(qobject_cast<QQuickItem *>(h.find("staleCard"))), error, 3000);
    auto tiles = itemsNamed(group, "mediaGroupTile");
    QCOMPARE(tiles.size(), 3);
    QTRY_VERIFY(itemsNamed(tiles[1], "mediaGroupFilm").value(0)->isVisible());
    QTRY_VERIFY(itemsNamed(tiles[2], "mediaGroupFilm").value(0)->isVisible());
    QVERIFY(!itemsNamed(tiles[1], "mediaGroupDisc").value(0)->isVisible());
    QVERIFY(!itemsNamed(tiles[2], "mediaGroupDisc").value(0)->isVisible());
    QVERIFY(itemsNamed(tiles[0], "mediaGroupDisc").value(0)->isVisible());
    QVERIFY(!itemsNamed(tiles[0], "mediaGroupFilm").value(0)->isVisible());
    QTRY_COMPARE(itemsNamed(player, "videoPoster").value(0)->property("status").toInt(), error);
    QVERIFY(!itemsNamed(player, "videoPoster").value(0)->isVisible());
    h.shot("video-posters-damaged");
    // the server's own damaged posters stay cached (fetched once, not at every look); a copy
    // damaged on its way is dropped, so the next look fetches it again
    QVERIFY(QFile::exists(dir + "/" + pGood + "-poster"));
    QVERIFY(QFile::exists(dir + "/" + pCut + "-poster"));
    QVERIFY(QFile::exists(dir + "/" + pScrambled + "-poster"));
    QCOMPARE(host.count("GET", "/blobs/" + pCut), 1);
    QVERIFY(!QFile::exists(dir + "/" + pStale + "-poster"));
    QCOMPARE(host.count("GET", "/blobs/" + pStale), 0);
}

// A message's own pictures and videos with two or more of them are one grid of uniform tiles
// (AttachmentGrid's grouped branch): a video among them is a tile like the rest — poster and
// play disc, or the film icon with none (however the mime is cased) — the click opens the
// viewer on the one tapped, and no video keeps its in-place player.
void SwitchboardTests::attachmentGridGroupsVideosWithPictures() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString shaA(64, 'a'), shaB(64, 'b'), shaV(64, 'e'), shaV2(64, 'f'), shaP(64, 'c');
    blobs.insert(shaA, pngOf(800, 800, QColor("#2f6fdf"), "a"));
    blobs.insert(shaB, pngOf(800, 800, QColor("#d0634b"), "b"));
    blobs.insert(shaV, QByteArray("video one"));
    blobs.insert(shaV2, QByteArray("video two"));
    blobs.insert(shaP, pngOf(1280, 800, QColor("#3faf6f"), "p"));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    QVERIFY2(h.load(R"(Rectangle {
            id: root
            color: Ui.bg
            AttachmentGrid { objectName: "grid"; x: 20; y: 20; alignLeft: true; maxWidth: 560
                items: [{ sha: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", name: "a.png", mime: "image/png", w: 800, h: 800 },
                        { sha: "eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", name: "clip.mp4", mime: "video/mp4", poster: { sha: "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc", w: 1280, h: 800 } },
                        { sha: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", name: "b.png", mime: "image/png", w: 800, h: 800 },
                        { sha: "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", name: "clip2.mp4", mime: "Video/MP4" }] }
            Lightbox { objectName: "lightbox" }
        })"), qPrintable(h.warnings.join("\n")));
    QObject *grid = h.find("grid");
    QVERIFY(grid);
    QQuickItem *gridItem = qobject_cast<QQuickItem *>(grid);
    QSignalSpy opened(grid, SIGNAL(openImage(QVariant,int)));
    auto tiles = itemsNamed(gridItem, "attachmentTile");
    QCOMPARE(tiles.size(), 4); // (all the media, mixed, as tiles)
    QVERIFY(itemsNamed(gridItem, "videoBar").isEmpty()); // (no video plays in place here)
    // the video with its poster: poster fetched, play disc over it, Download on the tile
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + shaP) > 0, 3000);
    QVERIFY(itemsNamed(tiles[1], "attachmentDisc").value(0)->isVisible());
    QVERIFY(!itemsNamed(tiles[1], "attachmentFilm").value(0)->isVisible());
    QVERIFY(itemsNamed(tiles[1], "attachmentDownload").value(0)->property("visible").toBool());
    // the video with none ("Video/MP4", cased differently): the film icon stands in
    QVERIFY(itemsNamed(tiles[3], "attachmentFilm").value(0)->isVisible());
    QVERIFY(!itemsNamed(tiles[3], "attachmentDisc").value(0)->isVisible());
    // the click opens the viewer on the one tapped, pictures and videos in one list
    h.click(tiles[1]);
    QTRY_COMPARE(opened.count(), 1);
    QCOMPARE(opened.at(0).at(1).toInt(), 1);
    h.click(tiles[3]); // ("Video/MP4", cased differently: still a video tile)
    QTRY_COMPARE(opened.count(), 2);
    QCOMPARE(opened.at(1).at(1).toInt(), 3);
    h.shot("attachment-grid-mixed");
}

// The window (Main.qml) and a picture's download: the viewer's Download opens the saver on the
// Downloads folder with the safe name; while its dialog is up Esc is the dialog's (the viewer
// under it stays), and once it closed the keys are the viewer's again; what the saver says
// shows as the window's toast, over the viewer, with Show in folder for a saved file.
void SwitchboardTests::windowDownloadsAPictureFromTheViewer() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    const QString sha(64, 'a');
    const QByteArray png = pngOf(640, 400, QColor("#2f6fdf"), "1");
    mw.custom = [png](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (!r.path.startsWith("/blobs/"))
            return false;
        out = png;
        return true;
    };
    seedWindow(mw.backend, mw.pid);
    QTemporaryDir downloads;
    mw.backend.m_downloadDir = downloads.path(); // (never the real Downloads)
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    auto *box = w->findChild<QQuickItem *>("lightbox");
    QObject *saver = w->findChild<QObject *>("imageSaver"), *toast = w->findChild<QObject *>("toast");
    QVERIFY(box && saver && toast);
    const QVariantList items{QVariantMap{{"sha", sha}, {"name", "../evil.html"}, {"mime", "image/png"}},
                             QVariantMap{{"sha", sha}, {"name", "second.png"}, {"mime", "image/png"}}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("shown").toBool());
    QTRY_VERIFY(box->hasActiveFocus());
    QQuickItem *dl = itemsNamed(box, "lightboxDownload").value(0);
    QVERIFY(dl);
    QTRY_VERIFY(dl->isVisible()); // (the viewer fades in)
    QTest::qWait(300);
    const QPoint at = dl->mapToScene(QPointF(dl->width() / 2, dl->height() / 2)).toPoint();
    QTest::mouseMove(w, at);
    QTest::qWait(50);
    QTest::mouseClick(w, Qt::LeftButton, {}, at);
    QTRY_COMPARE(QUrl(saver->property("selectedFile").toUrl()).toLocalFile(), QDir(downloads.path()).filePath("evil.html.png"));
    QCOMPARE(saver->property("returnFocus").value<QQuickItem *>(), box);
    // Esc while the dialog is up is the dialog's: the viewer under it stays
    if (QTest::qWaitFor([&] { return saver->property("visible").toBool(); }, 2000)) {
        QTest::keyClick(w, Qt::Key_Escape);
        QTest::qWait(300);
        QVERIFY2(box->property("shown").toBool(), "Esc in the save dialog closed the viewer under it");
    } else {
        qInfo("no save dialog on this platform: Esc under it isn't checked");
    }
    if (saver->property("visible").toBool())
        QMetaObject::invokeMethod(saver, "reject");
    else if (saver->property("returnFocus").value<QQuickItem *>()) // (no dialog: as if dismissed)
        QMetaObject::invokeMethod(saver, "rejected");
    QTRY_VERIFY(!saver->property("visible").toBool());
    QTRY_VERIFY(!saver->property("returnFocus").value<QQuickItem *>());
    w->requestActivate(); // (as the window manager does when a dialog's own window closes)
    QVERIFY(QTest::qWaitForWindowActive(w));
    QTRY_VERIFY(box->hasActiveFocus());
    QVERIFY(box->property("shown").toBool());
    QTest::keyClick(w, Qt::Key_Right);
    QCOMPARE(box->property("index").toInt(), 1);
    // how a download ended is the window's toast, over the viewer; a saved file offers its folder
    emit mw.backend.m_downloads->told("Saved evil.html.png", "Show in folder", "Save:x");
    QTRY_VERIFY(toast->property("shown").toBool());
    QCOMPARE(toast->property("message").toString(), QString("Saved evil.html.png"));
    QCOMPARE(toast->property("actionText").toString(), QString("Show in folder"));
    QVERIFY(toast->property("z").toReal() > box->property("z").toReal());
    emit mw.backend.m_downloads->told("Couldn't download evil.html.png: No longer on the server", QString(), "Save:x");
    QTRY_COMPARE(toast->property("message").toString(), QString("Couldn't download evil.html.png: No longer on the server"));
    QCOMPARE(toast->property("actionText").toString(), QString());
    toast->setProperty("shown", false);
    // with the dialog gone, Esc is the viewer's again
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!box->property("shown").toBool());
    QStringList own;
    for (const QString &x : mw.warnings)
        if (QRegularExpression("(Main|Lightbox|ImageSaver|Toast)\\.qml").match(x).hasMatch())
            own << x;
    QVERIFY2(own.isEmpty(), qPrintable(own.join("\n")));
}

// The composer's strip: tapping a thumbnail opens it, its remove button takes it off
// (and opens nothing); the message sends the server's refs.
void SwitchboardTests::attachmentStripTapAndRemove() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/AttachmentStrip.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(600, 72);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QObject *strip = view.rootObject();
    QSignalSpy opened(strip, SIGNAL(openImage(QVariant,int)));
    const QVariantList refs{QVariantMap{{"sha", QString(64, 'a')}, {"name", "a.png"}, {"mime", "image/png"}, {"size", 10}},
                            QVariantMap{{"sha", QString(64, 'b')}, {"name", "b.txt"}, {"mime", "text/plain"}, {"size", 5}}};
    QMetaObject::invokeMethod(strip, "restore", Q_ARG(QVariant, QVariant(refs)));
    QTRY_COMPARE(strip->property("count").toInt(), 2);
    strip->setProperty("chatId", "another"); // each chat keeps its own files
    QCOMPARE(strip->property("count").toInt(), 0);
    strip->setProperty("chatId", "");
    QCOMPARE(strip->property("count").toInt(), 2);
    QTest::qWait(400); // the add transition

    QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(30, 44)); // the thumbnail
    QTRY_COMPARE(opened.count(), 1);
    { // the viewer gets the waiting pictures (not the text file), from the one clicked
        const QVariantList pics = opened.at(0).at(0).value<QJSValue>().toVariant().toList();
        QCOMPARE(pics.size(), 1);
        QVERIFY(pics[0].toMap().value("url").toString().endsWith("/picture/" + QString(64, 'a')));
        QCOMPARE(opened.at(0).at(1).toInt(), 0);
    }

    // hovering shows its remove button (clicked before the tile's tooltip shows: in this
    // short window it would cover the button)
    QTest::mouseMove(&view, QPoint(400, 40), 50);
    QTest::qWait(200);
    QTest::mouseMove(&view, QPoint(59, 12), 20);
    QTest::qWait(250);
    QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(59, 12));
    QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(59, 12), 80);
    QTRY_COMPARE(strip->property("count").toInt(), 1);
    QCOMPARE(opened.count(), 1);
    QVariant out;
    QMetaObject::invokeMethod(strip, "refs", Q_RETURN_ARG(QVariant, out));
    const QVariantList left = out.value<QJSValue>().toVariant().toList();
    QCOMPARE(left.size(), 1);
    QCOMPARE(left[0].toMap().value("name").toString(), QString("b.txt"));
}

// A helper's files, forwarded to the main chat (media with "from"): one row per run of files
// from the same helper, attributed to it, the same live and replayed. The chat's own files
// stay media rows of their own.
void SwitchboardTests::helperMediaGroupsUnderTheHelper() {
    auto media = [](qint64 id, const char *sha, const char *name, const char *from, const char *mime = "image/png") {
        QVariantMap p{{"sha", QString(64, sha[0])}, {"name", name}, {"mime", mime}, {"size", 10}, {"caption", QString("what %1 shows").arg(name)}};
        if (*from)
            p.insert({{"from", from}, {"role", "implementer"}, {"title", "Drag and drop"}});
        return ev(id, "media", p);
    };
    const QVariantList evs{
        ev(1, "subagent_started", {{"child", "th_2"}, {"role", "implementer"}, {"title", "Drag and drop"}}),
        media(2, "a", "01-empty.png", "th_2"),
        media(3, "b", "02-attached.png", "th_2"),
        media(4, "c", "notes.pdf", "th_2", "application/pdf"),
        media(5, "d", "other.png", "th_3"),
        media(6, "e", "mine.png", ""),
        media(7, "f", "04-limit.png", "th_2"),
    };
    ChatModel live, history;
    for (const auto &e : evs)
        live.apply(e.toMap());
    history.load(evs);
    auto shape = [](const ChatModel &m) {
        QStringList out;
        for (const auto &it : m.items()) {
            QStringList names;
            for (const auto &f : it.meta.value("items").toList())
                names << f.toMap().value("name").toString();
            out << it.kind + "/" + it.meta.value("from").toString() + "/" + names.join(",");
        }
        return out;
    };
    QCOMPARE(shape(history), shape(live));
    QCOMPARE(shape(live), (QStringList{"helper//", "helperMedia/th_2/01-empty.png,02-attached.png,notes.pdf",
                                       "helperMedia/th_3/other.png", "media//", "helperMedia/th_2/04-limit.png"}));
    const auto &row = live.items()[1];
    QCOMPARE(row.title, QString("Drag and drop"));
    const QVariantMap first = row.meta.value("items").toList().first().toMap();
    QCOMPARE(first.value("sha").toString(), QString(64, 'a'));
    QCOMPARE(first.value("mime").toString(), QString("image/png"));
    // each file keeps its own caption (it's shown under that picture, not in a list)
    for (const auto &f : row.meta.value("items").toList())
        QCOMPARE(f.toMap().value("caption").toString(), QString("what %1 shows").arg(f.toMap().value("name").toString()));
    QCOMPARE(live.items()[3].text, QString("what mine.png shows")); // (the chat's own: the row's text)
}

// Consecutive media events — pictures and videos, nothing between — are one grouped block
// (a "mediaGroup" row holding the events' fields as items), the same live and replayed. A
// document or file is a media row of its own and breaks a run; a lone picture or video stays
// a media row of its own (design: chat timeline, grouped media).
void SwitchboardTests::consecutiveMediaGroups() {
    auto media = [](qint64 id, const char *sha, const char *name, const char *mime) {
        QVariantMap p{{"sha", QString(64, sha[0])}, {"name", name}, {"mime", mime}, {"size", 10},
                      {"caption", QString("what %1 shows").arg(name)}, {"w", 1280}, {"h", 800}};
        if (QString(mime).startsWith("video/", Qt::CaseInsensitive))
            p.insert("poster", QVariantMap{{"sha", QString(64, 'p')}, {"w", 960}, {"h", 540}});
        return ev(id, "media", p);
    };
    const QVariantList evs{
        ev(1, "user_message", {{"text", "go"}}),
        media(2, "a", "a.png", "image/png"),
        media(3, "b", "b.png", "image/png"),
        media(4, "c", "c.mp4", "video/mp4"),
        ev(5, "assistant_text", {{"message_id", "m1"}, {"text", "Done."}}),
        media(6, "d", "d.png", "image/png"),
        media(7, "e", "e.pdf", "application/pdf"), // a document: its own row, and it breaks a run
        media(8, "f", "f.png", "image/png"),
        media(9, "g", "g.png", "image/png"),
        media(10, "h", "h.png", "Image/PNG"), // cased differently: still groups (Android's do)
        media(11, "i", "i.mp4", "Video/MP4"),
    };
    ChatModel live, history;
    for (const auto &e : evs)
        live.apply(e.toMap());
    history.load(evs);
    auto shape = [](const ChatModel &m) {
        QStringList out;
        for (const auto &it : m.items()) {
            QStringList names;
            for (const auto &f : it.meta.value("items").toList())
                names << f.toMap().value("name").toString();
            out << it.kind + "/" + it.title + (names.isEmpty() ? QString() : "/" + names.join(","));
        }
        return out;
    };
    QCOMPARE(shape(history), shape(live));
    QCOMPARE(shape(live), (QStringList{"user/", "mediaGroup//a.png,b.png,c.mp4", "assistant/",
                                       "media/d.png", "media/e.pdf",
                                       "mediaGroup//f.png,g.png,h.png,i.mp4"}));
    // the group holds the events' fields: a picture's size and a video's poster with it
    const QVariantList files = live.items()[1].meta.value("items").toList();
    QCOMPARE(files.size(), 3);
    const QVariantMap first = files.first().toMap();
    QCOMPARE(first.value("sha").toString(), QString(64, 'a'));
    QCOMPARE(first.value("mime").toString(), QString("image/png"));
    QCOMPARE(first.value("w").toInt(), 1280);
    QCOMPARE(first.value("caption").toString(), QString("what a.png shows"));
    const QVariantMap video = files.last().toMap();
    QCOMPARE(video.value("mime").toString(), QString("video/mp4"));
    QCOMPARE(video.value("poster").toMap().value("sha").toString(), QString(64, 'p'));
    // the second group formed from the four after the document (the run before it broke): the
    // mixed-case ones among them group with the rest, as Android's do
    QCOMPARE(live.items()[5].meta.value("items").toList().size(), 4);
    QCOMPARE(live.items()[1].title, QString()); // (the group's captions live in the viewer)
    // a group as the very first row (a chat that opens with the agent's pictures)
    ChatModel firstRow;
    firstRow.apply(media(1, "a", "a.png", "image/png"));
    firstRow.apply(media(2, "b", "b.png", "image/png"));
    QCOMPARE(firstRow.rowCount(), 1);
    QCOMPARE(firstRow.items()[0].kind, QString("mediaGroup"));
    QCOMPARE(firstRow.items()[0].meta.value("items").toList().size(), 2);
    // a live media event while the agent's text streams: the group forms before the streamed
    // tail (the same placement helperMedia's files take), and the stored text lands in the
    // tail's row after it
    ChatModel streamed;
    streamed.apply(ev(1, "assistant_delta", {{"message_id", "m1"}, {"text", "Hel"}}));
    streamed.apply(media(2, "a", "a.png", "image/png"));
    streamed.apply(media(3, "b", "b.png", "image/png"));
    QCOMPARE(streamed.rowCount(), 2);
    QCOMPARE(streamed.items()[0].kind, QString("mediaGroup"));
    QCOMPARE(streamed.items()[0].meta.value("items").toList().size(), 2);
    QVERIFY(streamed.items()[1].streaming);
    streamed.apply(ev(4, "assistant_text", {{"message_id", "m1"}, {"text", "Hello!"}}));
    QCOMPARE(streamed.rowCount(), 2);
    QCOMPARE(streamed.items()[0].kind, QString("mediaGroup"));
    QCOMPARE(streamed.items()[1].kind, QString("assistant"));
    QCOMPARE(streamed.items()[1].text, QString("Hello!"));
    QVERIFY(!streamed.items()[1].streaming);
}

// A message's pictures: a lone one is a thumbnail 240 px on its long side (the shape kept,
// clamped), several tile; labelled, each carries its caption under it, two to a row; a
// click opens the viewer on the message's pictures (not its other files) at the one clicked.
void SwitchboardTests::attachmentGridThumbnailsAndCaptions() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QList<QColor> colors{QColor("#2f6fdf"), QColor("#d0634b"), QColor("#3a9d5d"), QColor("#8a55c8")};
    for (int i = 0; i < 4; i++)
        blobs.insert(QString(64, QChar('a' + i)), pngOf(i == 1 ? 500 : 1600, i == 1 ? 1500 : 1000, colors[i], QString::number(i + 1)));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 760, 820);
    QVERIFY2(h.load(R"(Rectangle {
            color: Ui.bg
            Column {
                x: 20; y: 20; spacing: 24; width: 560
                AttachmentGrid { objectName: "wide"; alignLeft: true; labelled: true; maxWidth: 560
                    items: [{ sha: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", name: "wide.png", mime: "image/png", w: 1600, h: 1000,
                              caption: "The settings page after the fix: the save button sits under the form." }] }
                AttachmentGrid { objectName: "tall"; alignLeft: true; maxWidth: 560
                    items: [{ sha: "bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb", name: "tall.png", mime: "image/png", w: 500, h: 1500 }] }
                AttachmentGrid { objectName: "gallery"; alignLeft: true; labelled: true; maxWidth: 560
                    items: [{ sha: "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa", name: "01-empty.png", mime: "image/png", caption: "Empty state: no chats yet, the composer is disabled." },
                            { sha: "cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc", name: "02-one.png", mime: "image/png", caption: "One chat: its card shows the model and the status, and a long caption is cut after three lines so the grid stays tidy and readable." },
                            { sha: "dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd", name: "03-notes.png", mime: "image/png", caption: "" },
                            { sha: "eeee", name: "notes.pdf", mime: "application/pdf", size: 2048, caption: "the notes" }] }
            }
        })"), qPrintable(h.warnings.join("\n")));
    QObject *wide = h.find("wide"), *tall = h.find("tall"), *gallery = h.find("gallery");
    QVERIFY(wide && tall && gallery);
    auto tiles = [&](QObject *grid) { return itemsNamed(qobject_cast<QQuickItem *>(grid), "attachmentTile"); };
    auto captions = [&](QObject *grid) {
        QStringList out;
        for (QQuickItem *c : itemsNamed(qobject_cast<QQuickItem *>(grid), "attachmentCaption"))
            if (c->isVisible())
                out << c->property("text").toString();
        return out;
    };
    // a lone picture: a thumbnail, its long side 240, the shape from its size
    QCOMPARE(tiles(wide).size(), 1);
    QCOMPARE(tiles(wide)[0]->width(), 240.0);
    QCOMPARE(tiles(wide)[0]->height(), 150.0);
    QCOMPARE(tiles(tall)[0]->height(), 240.0);
    QCOMPARE(tiles(tall)[0]->width(), 80.0);
    QCOMPARE(captions(wide), QStringList{"The settings page after the fix: the save button sits under the form."});
    QVERIFY(captions(tall).isEmpty()); // (not labelled: a user's upload)
    // several, labelled: two to a row, each caption under its own tile, cut at three lines
    QCOMPARE(gallery->property("cols").toInt(), 2);
    const auto g = tiles(gallery);
    QCOMPARE(g.size(), 3);
    QCOMPARE(g[0]->mapToScene({0, 0}).y(), g[1]->mapToScene({0, 0}).y());
    QVERIFY(g[2]->mapToScene({0, 0}).y() > g[0]->mapToScene({0, 0}).y());
    QCOMPARE(captions(gallery), (QStringList{"Empty state: no chats yet, the composer is disabled.",
                                             "One chat: its card shows the model and the status, and a long caption is cut after three lines so the grid stays tidy and readable."}));
    for (QQuickItem *c : itemsNamed(qobject_cast<QQuickItem *>(gallery), "attachmentCaption")) {
        QVERIFY(c->property("lineCount").toInt() <= 3);
        if (c->isVisible()) {
            QCOMPARE(c->width(), g[0]->width());
            // under its tile
            QQuickItem *tile = c->parentItem()->childItems().first();
            QVERIFY(c->mapToScene({0, 0}).y() >= tile->mapToScene({0, tile->height()}).y());
        }
    }
    QVERIFY(itemsNamed(qobject_cast<QQuickItem *>(gallery), "attachmentCaption")[1]->property("truncated").toBool());
    // the pictures arrived from the server
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + QString(64, 'c')) > 0, 3000);
    QTest::qWait(300);
    // a picture's shape is remembered once it has loaded (its next showing reserves its room)
    const QString shape = "((s) => s[0] > 0 ? s[1] / s[0] : 0)(Ui.imageSize(\"" + QString(64, 'c') + "\"))";
    QTRY_COMPARE_WITH_TIMEOUT(h.eval(gallery, shape).toDouble(), 1000.0 / 1600.0, 3000);
    // a click opens the viewer on the three pictures, at the one clicked
    QSignalSpy opened(gallery, SIGNAL(openImage(QVariant,int)));
    const QPointF at = g[1]->mapToScene({g[1]->width() / 2, g[1]->height() / 2});
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at.toPoint());
    QTRY_COMPARE(opened.count(), 1);
    const QVariantList pics = opened.at(0).at(0).value<QJSValue>().toVariant().toList();
    QCOMPARE(pics.size(), 3);
    QCOMPARE(opened.at(0).at(1).toInt(), 1);
    QCOMPARE(pics[1].toMap().value("name").toString(), QString("02-one.png"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("attachment-grid");
}

// The viewer steps through a message's pictures: the arrows and Left/Right move (and stop
// at the ends), "2 / 3" and the caption follow; the wheel zooms and a click on the picture,
// zoomed or not, leaves it open; a click on the dark background closes it.
void SwitchboardTests::lightboxStepsThroughAMessagesPictures() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QList<QColor> colors{QColor("#2f6fdf"), QColor("#d0634b"), QColor("#3a9d5d")};
    for (int i = 0; i < 3; i++)
        blobs.insert(QString(64, QChar('a' + i)), pngOf(1200, 800, colors[i], QString::number(i + 1)));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    // (a composer with the keys, as in the app: its arrow keys mustn't keep the viewer's)
    QVERIFY2(h.load("Rectangle { color: Ui.bg; TextArea { objectName: \"composer\"; width: 300; height: 40; text: \"draft\"; focus: true }"
                    " Lightbox { objectName: \"lightbox\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *box = h.find("lightbox");
    QVERIFY(box);
    auto *composer = qobject_cast<QQuickItem *>(h.find("composer"));
    QVERIFY(composer);
    composer->forceActiveFocus();
    QTRY_VERIFY(composer->hasActiveFocus());
    QVariantList items;
    for (int i = 0; i < 3; i++)
        items << QVariantMap{{"sha", QString(64, QChar('a' + i))}, {"name", QString("0%1-step.png").arg(i + 1)}, {"mime", "image/png"},
                             {"caption", i == 1 ? "" : QString("Step %1: what the screen shows after it.").arg(i + 1)}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("visible").toBool());
    auto shown = [&](const char *name) { return h.showing(name) ? h.showing(name)->property("text").toString() : QString(); };
    QQuickItem *pic = h.showing("lightboxImage");
    QVERIFY(pic);
    QTRY_COMPARE_WITH_TIMEOUT(pic->property("status").toInt(), 1, 3000); // Image.Ready
    QCOMPARE(shown("lightboxCounter"), QString("1 / 3"));
    QCOMPARE(shown("lightboxCaption"), QString("Step 1: what the screen shows after it."));
    QCOMPARE(shown("lightboxName"), QString("01-step.png"));
    h.shot("lightbox-first");

    QVERIFY(qobject_cast<QQuickItem *>(box)->hasActiveFocus()); // the keys are the viewer's now
    QTest::keyClick(&h.view, Qt::Key_Left); // (the first: stays)
    QCOMPARE(box->property("index").toInt(), 0);
    QTest::keyClick(&h.view, Qt::Key_Right);
    QCOMPARE(box->property("index").toInt(), 1);
    QCOMPARE(shown("lightboxCounter"), QString("2 / 3"));
    QCOMPARE(shown("lightboxCaption"), QString()); // (none for this one)
    QCOMPARE(shown("lightboxName"), QString("02-step.png"));
    QQuickItem *next = h.showing("lightboxNext");
    QVERIFY(next);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, next->mapToScene({20, 20}).toPoint());
    QTRY_COMPARE(box->property("index").toInt(), 2);
    QCOMPARE(shown("lightboxCaption"), QString("Step 3: what the screen shows after it."));
    QTest::keyClick(&h.view, Qt::Key_Right); // (the last: stays)
    QCOMPARE(box->property("index").toInt(), 2);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, next->mapToScene({20, 20}).toPoint()); // (disabled: nor closes)
    QTest::qWait(50);
    QVERIFY(box->property("shown").toBool());
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, h.showing("lightboxPrev")->mapToScene({20, 20}).toPoint());
    QTRY_COMPARE(box->property("index").toInt(), 1);
    QTRY_COMPARE_WITH_TIMEOUT(pic->property("status").toInt(), 1, 3000);

    // a click on the picture leaves it open; the wheel zooms in on it, and still
    const QPoint mid(500, 380);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, mid);
    QTest::qWait(400); // (past a double click)
    QVERIFY(box->property("shown").toBool());
    QWheelEvent wheel(QPointF(mid), h.view.mapToGlobal(QPointF(mid)), QPoint(), QPoint(0, 480), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&h.view, &wheel);
    QTRY_VERIFY(box->property("zoom").toReal() > 1.5);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(150, 380));
    QTest::qWait(400);
    QVERIFY2(box->property("shown").toBool(), "a click on the zoomed picture closed the viewer");
    h.shot("lightbox-zoomed");
    QTest::keyClick(&h.view, Qt::Key_Right); // stepping on resets the zoom
    QCOMPARE(box->property("index").toInt(), 2);
    QCOMPARE(box->property("zoom").toReal(), 1.0);
    h.shot("lightbox-last");

    // the close button, and the dark background, close it
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(30, 140));
    QTRY_VERIFY(!box->property("shown").toBool());
    QVERIFY(composer->hasActiveFocus()); // and back to the composer
    QCOMPARE(composer->property("cursorPosition").toInt(), 0); // (whose caret the arrows never moved)
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 1));
    QCOMPARE(box->property("index").toInt(), 1);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, h.showing("lightboxClose")->mapToScene({20, 20}).toPoint());
    QTRY_VERIFY(!box->property("shown").toBool());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A tap on the picture folds the bars away and back (Android parity); a double tap stays the
// zoom's (it never folds), and the wheel zoom and the background close are untouched.
void SwitchboardTests::lightboxTapFoldsTheBars() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    blobs.insert(QString(64, QChar('a')), pngOf(1200, 800, QColor("#2f6fdf"), "1"));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 760);
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Lightbox { objectName: \"lightbox\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *box = h.find("lightbox");
    QVERIFY(box);
    QVariantList items;
    items << QVariantMap{{"sha", QString(64, QChar('a'))}, {"name", "fold.png"}, {"mime", "image/png"}, {"caption", "Step 1: what it shows."}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("visible").toBool());
    QQuickItem *pic = h.showing("lightboxImage");
    QVERIFY(pic);
    QTRY_COMPARE_WITH_TIMEOUT(pic->property("status").toInt(), 1, 3000); // Image.Ready
    auto hold = [&] { if (!qEnvironmentVariable("SB_RECORDING").isEmpty()) QTest::qWait(900); }; // (filmed: let each state settle on screen)
    h.shot("fold-bars-visible");
    hold();

    // a lone tap on the picture folds the bars away, and a second brings them back
    QVERIFY(box->property("barsVisible").toBool());
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(500, 380));
    QTRY_VERIFY(!box->property("barsVisible").toBool());
    QTest::qWait(200); // (let the fade finish before the next tap)
    h.shot("fold-bars-folded");
    hold();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(500, 380));
    QTRY_VERIFY(box->property("barsVisible").toBool());
    QTest::qWait(200);
    hold();

    // a double tap is the zoom's: it zooms in and leaves the bars showing (no fold queued)
    QTest::mouseDClick(&h.view, Qt::LeftButton, {}, QPoint(500, 380));
    QTRY_VERIFY(box->property("zoom").toReal() > 2.0);
    QTest::qWait(600); // (past the double-click window: a fold queued by it would have fired)
    QVERIFY2(box->property("barsVisible").toBool(), "a double tap folded the bars");
    h.shot("fold-zoomed");
    hold();

    // the wheel still zooms (out here); closing is the existing test's, and zoomed in the
    // picture fills the frame, so there is no dark background left to tap
    QWheelEvent wheel(QPointF(500, 380), h.view.mapToGlobal(QPointF(500, 380)), QPoint(), QPoint(0, -480), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
    QCoreApplication::sendEvent(&h.view, &wheel);
    QTRY_VERIFY(box->property("zoom").toReal() < 2.0);
    hold();
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A long picture is readable: it loads at its own size, opens fitted, a double click or the
// buttons and keys take it to 100% and more, it pans to its very ends and never off the view.
void SwitchboardTests::lightboxReadsALongPicture() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    blobs.insert(QString(64, 'a'), longPageOf(1000, 12000));
    blobs.insert(QString(64, 'b'), pngOf(300, 200, QColor("#2f6fdf"), "1"));
    blobs.insert(QString(64, 'c'), "not a picture");
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1280, 800);
    QVERIFY2(h.load("Rectangle { color: Ui.bg; property int wheels: 0;"
                    " WheelHandler { acceptedDevices: PointerDevice.Mouse | PointerDevice.TouchPad; onWheel: parent.wheels++ }"
                    " Lightbox { objectName: \"lightbox\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *box = h.find("lightbox");
    QVERIFY(box);
    QVariantList items;
    for (const char c : {'a', 'b', 'c'})
        items << QVariantMap{{"sha", QString(64, c)}, {"name", QString("%1.png").arg(c)}, {"mime", "image/png"}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, items), Q_ARG(QVariant, 0));
    QTRY_VERIFY(box->property("visible").toBool());
    QQuickItem *pic = h.showing("lightboxImage");
    QVERIFY(pic);
    QTRY_VERIFY_WITH_TIMEOUT(box->property("ready").toBool(), 10000);
    QCOMPARE(pic->implicitWidth(), 1000.0); // (neither scaled down nor up)
    QCOMPARE(pic->implicitHeight(), 12000.0);
    auto zoom = [&] { return box->property("zoom").toReal(); };
    auto percent = [&] { return h.showing("lightboxActual")->property("label").toString(); };
    // the picture's edges on screen
    auto top = [&] { return pic->mapToScene({pic->width() / 2, (pic->height() - pic->property("paintedHeight").toReal()) / 2}).y(); };
    auto bottom = [&] { return pic->mapToScene({pic->width() / 2, (pic->height() + pic->property("paintedHeight").toReal()) / 2}).y(); };
    const QPoint mid(640, 400);
    QCOMPARE(zoom(), 1.0);
    QTRY_COMPARE(pic->opacity(), 1.0);
    QTRY_COMPARE(pic->scale(), 1.0);
    h.shot("lightbox-long-fit");

    // a double click beside the sliver it is at fit still means the picture
    QTest::mouseDClick(&h.view, Qt::LeftButton, {}, mid + QPoint(80, 0));
    QTRY_COMPARE(percent(), QString("100%"));
    QVERIFY(box->property("shown").toBool());
    QTest::qWait(QGuiApplication::styleHints()->mouseDoubleClickInterval() + 100);
    h.shot("lightbox-long-actual");

    // drag, then the keys, to the ends: they stop at the view's edges
    const qreal before = top();
    QTest::mousePress(&h.view, Qt::LeftButton, {}, mid);
    for (int y = 0; y <= 200; y += 20)
        QTest::mouseMove(&h.view, mid - QPoint(0, y));
    QTest::mouseRelease(&h.view, Qt::LeftButton, {}, mid - QPoint(0, 200));
    QVERIFY2(top() < before - 100, "a drag didn't pan");
    QVERIFY(box->property("shown").toBool());
    QTest::keyClick(&h.view, Qt::Key_End);
    const qreal floor = h.showing("lightboxName")->mapToScene({0, 0}).y();
    QVERIFY2(bottom() <= floor && bottom() > floor - 40, qPrintable(QString("the end is at %1, the bar at %2").arg(bottom()).arg(floor)));
    h.shot("lightbox-long-end");
    const qreal end = bottom();
    QTest::keyClick(&h.view, Qt::Key_Down);
    QTest::keyClick(&h.view, Qt::Key_PageDown);
    QCOMPARE(bottom(), end);
    QTest::keyClick(&h.view, Qt::Key_PageUp);
    QVERIFY(bottom() > end + 300);
    QTest::keyClick(&h.view, Qt::Key_Home);
    QVERIFY(qAbs(top() - 52) < 1);

    // the wheel over the bars is nobody's: neither the zoom's nor the chat's under the viewer
    const qreal at = zoom();
    for (const QPointF p : {QPointF(300, 20), QPointF(300, 790)}) {
        QWheelEvent wheel(p, h.view.mapToGlobal(p), QPoint(), QPoint(0, 480), Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(&h.view, &wheel);
    }
    QCOMPARE(zoom(), at);
    // a notch as Hyprland sends it, from a TouchPad-typed device; a touchpad's gesture by its pixels
    QPointingDevice pad("touchpad", 8589934597, QInputDevice::DeviceType::TouchPad, QPointingDevice::PointerType::Finger,
                        QInputDevice::Capability::Position | QInputDevice::Capability::Scroll | QInputDevice::Capability::PixelScroll, 2, 3);
    const auto padWheel = [&](QPoint pixels, QPoint angle, Qt::ScrollPhase phase) {
        QWheelEvent wheel(QPointF(mid), h.view.mapToGlobal(QPointF(mid)), pixels, angle, Qt::NoButton, Qt::NoModifier, phase, false, Qt::MouseEventNotSynthesized, &pad);
        QCoreApplication::sendEvent(&h.view, &wheel);
    };
    padWheel({0, 15}, {0, 120}, Qt::NoScrollPhase);
    QVERIFY(qAbs(zoom() / at - std::pow(1.0015, 120)) < 0.001);
    const qreal notched = zoom();
    padWheel({0, 10}, {0, 120}, Qt::ScrollUpdate);
    QVERIFY(qAbs(zoom() / notched - std::pow(1.004, 10)) < 0.001);
    QCOMPARE(h.view.rootObject()->property("wheels").toInt(), 0);

    // the buttons and keys; quick clicks on + up to the limit don't count as a double click
    QTest::keyClick(&h.view, Qt::Key_0);
    QCOMPARE(zoom(), 1.0);
    QTest::keyClick(&h.view, Qt::Key_Plus);
    QCOMPARE(zoom(), 1.25);
    QTest::keyClick(&h.view, Qt::Key_Minus);
    QCOMPARE(zoom(), 1.0);
    QTest::keyClick(&h.view, Qt::Key_1);
    QCOMPARE(percent(), QString("100%"));
    const QPoint plus = h.showing("lightboxZoomIn")->mapToScene({20, 20}).toPoint();
    for (int i = 0; i < 12; i++)
        QTest::mouseClick(&h.view, Qt::LeftButton, {}, plus);
    QCOMPARE(percent(), QString("400%"));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, h.showing("lightboxActual")->mapToScene({20, 20}).toPoint());
    QCOMPARE(percent(), QString("100%"));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, h.showing("lightboxFit")->mapToScene({20, 20}).toPoint());
    QCOMPARE(zoom(), 1.0);

    // another window size: the same size on screen, the same line in the middle
    QTest::keyClick(&h.view, Qt::Key_1);
    QTest::keyClick(&h.view, Qt::Key_PageDown);
    auto lineInTheMiddle = [&] { return (top() + bottom()) / 2 - h.showing("lightboxPrev")->mapToScene({0, h.showing("lightboxPrev")->height() / 2}).y(); };
    const qreal line = lineInTheMiddle();
    h.view.resize(1280, 1000);
    QTRY_COMPARE(box->property("height").toReal(), 1000.0);
    QTRY_COMPARE(percent(), QString("100%"));
    QVERIFY2(qAbs(lineInTheMiddle() - line) < 1, qPrintable(QString("%1, was %2").arg(lineInTheMiddle()).arg(line)));
    QTest::keyClick(&h.view, Qt::Key_End);
    h.view.resize(900, 560);
    QTRY_VERIFY(bottom() <= h.showing("lightboxName")->mapToScene({0, 0}).y() && bottom() > 400);
    QVERIFY(h.showing("lightboxCounter")->mapToScene({h.showing("lightboxCounter")->width(), 0}).x()
            < h.showing("lightboxZoomOut")->mapToScene({0, 0}).x() - 10);

    // a small picture: its own size is less than the fit
    QTest::keyClick(&h.view, Qt::Key_Right);
    QTRY_VERIFY(box->property("ready").toBool());
    QCOMPARE(pic->implicitWidth(), 300.0);
    QTest::keyClick(&h.view, Qt::Key_1);
    QCOMPARE(percent(), QString("100%"));
    QVERIFY(zoom() < 1);
    // one that isn't a picture says so
    QVERIFY(!h.showing("lightboxError"));
    QTest::keyClick(&h.view, Qt::Key_Right);
    QTRY_VERIFY(h.showing("lightboxError"));
    h.shot("lightbox-error");
    QTest::keyClick(&h.view, Qt::Key_Left);
    QTRY_VERIFY(box->property("ready").toBool());
    QVERIFY(!h.showing("lightboxError"));
    QCOMPARE(pic->implicitWidth(), 300.0);
    // closed: the picture is let go
    QMetaObject::invokeMethod(box, "hide");
    QTRY_VERIFY(!box->property("visible").toBool());
    QCOMPARE(pic->property("source").toUrl(), QUrl());

    // one still on its way: a click where it will be doesn't close the viewer
    QTcpServer silent;
    QVERIFY(silent.listen(QHostAddress::LocalHost));
    const QVariantList slow{QVariantMap{{"url", QString("http://127.0.0.1:%1/x.png").arg(silent.serverPort())}, {"name", "x.png"}, {"mime", "image/png"}}};
    QMetaObject::invokeMethod(box, "show", Q_ARG(QVariant, slow), Q_ARG(QVariant, 0));
    QTRY_COMPARE(box->property("opacity").toReal(), 1.0);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, QPoint(450, 300));
    QVERIFY(box->property("shown").toBool());
    QMetaObject::invokeMethod(box, "hide");
    const QStringList bad = h.bad().filter(QRegularExpression("^(?!.*Unsupported image format)")); // (the broken one's own)
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Pictures in a chat (pictures with SB_SHOTS): a user's two uploads tile without names, the
// agent's own picture is a thumbnail with its caption, a helper's pictures each carry theirs;
// a click opens the viewer on that message's pictures only.
void SwitchboardTests::chatPanePictures() {
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QList<QColor> colors{QColor("#2f6fdf"), QColor("#d0634b"), QColor("#3a9d5d"), QColor("#8a55c8"), QColor("#c2933a"), QColor("#4a8fa8")};
    for (int i = 0; i < 6; i++)
        blobs.insert(QString(64, QChar('a' + i)), pngOf(1280, 800, colors[i], QString::number(i + 1)));
    serveBlobs(host, blobs);
    AppHarness h(host.url(), "dark", 1000, 1100);
    Backend &backend = h.backend;
    const QString pid = "pj_pictures";
    backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", pid}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", ""},
                                                 {"title", "Main chat"}, {"status", "idle"}, {"created", 1}, {"branch", ""}});
    backend.m_threads.insert("h1", QVariantMap{{"id", "h1"}, {"project_id", pid}, {"parent_id", "main"}, {"kind", "sub"}, {"role", "frontend"},
                                               {"title", "Settings redesign"}, {"status", "idle"}, {"created", 2}, {"branch", ""}});
    backend.m_projects = {QVariantMap{{"id", pid}, {"name", "Demo"}}};
    backend.m_projectId = pid;
    backend.rebuildTree();
    auto pic = [](char c, const QString &name) {
        return QVariantMap{{"sha", QString(64, c)}, {"name", name}, {"mime", "image/png"}, {"size", 2048}, {"w", 1280}, {"h", 800}};
    };
    backend.m_chat.apply(ev(1, "user_message", {{"text", "These two look off, can you check?"}, {"attachments", QVariantList{pic('a', "before.png"), pic('b', "after.png")}}}));
    QVariantMap own = pic('c', "fixed.png");
    own.insert("caption", "The fixed layout: the buttons line up with the form again.");
    backend.m_chat.apply(ev(2, "media", own));
    const char *caps[] = {"Empty state: no projects yet.", "One project open, with its chats listed under it.",
                          "The settings page: every field has its label above it and the save button is at the bottom right."};
    for (int i = 0; i < 3; i++) {
        QVariantMap m = pic('d' + i, QString("0%1-shot.png").arg(i + 1));
        m.insert({{"caption", caps[i]}, {"from", "h1"}, {"role", "frontend"}, {"title", "Settings redesign"}});
        backend.m_chat.apply(ev(3 + i, "media", m));
    }
    backend.m_threadId = "main";
    QVERIFY2(h.load("ChatPane { objectName: \"pane\" }"), qPrintable(h.warnings.join("\n")));
    emit backend.threadSelected();
    emit backend.threadChanged();
    QObject *pane = h.view.rootObject();
    QVERIFY(pane);
    QTRY_VERIFY_WITH_TIMEOUT(host.count("GET", "/blobs/" + QString(64, 'f')) > 0, 3000);
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "attachmentTile").size(), 6);
    QTest::qWait(300);
    auto tiles = itemsNamed(h.view.contentItem(), "attachmentTile"); // (in reading order)
    std::sort(tiles.begin(), tiles.end(), [](QQuickItem *a, QQuickItem *b) {
        const QPointF pa = a->mapToScene({0, 0}), pb = b->mapToScene({0, 0});
        return pa.y() != pb.y() ? pa.y() < pb.y() : pa.x() < pb.x();
    });
    QCOMPARE(tiles[2]->width(), 240.0); // the agent's own picture: a thumbnail
    QCOMPARE(tiles[2]->height(), 150.0);
    QStringList under;
    for (QQuickItem *c : itemsNamed(h.view.contentItem(), "attachmentCaption"))
        if (c->isVisible())
            under << c->property("text").toString();
    under.sort();
    QStringList want{caps[0], caps[1], caps[2], "The fixed layout: the buttons line up with the form again."};
    want.sort();
    QCOMPARE(under, want);
    QVERIFY(!h.texts().contains("before.png")); // (a user's uploads: no names under them)
    QSignalSpy opened(pane, SIGNAL(openImage(QVariant,int)));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, tiles[4]->mapToScene({40, 40}).toPoint());
    QTRY_COMPARE(opened.count(), 1);
    const QVariantList got = opened.at(0).at(0).value<QJSValue>().toVariant().toList();
    QCOMPARE(got.size(), 3); // the helper's three, not every picture in the chat
    QCOMPARE(opened.at(0).at(1).toInt(), 1);
    QCOMPARE(got[1].toMap().value("caption").toString(), QString(caps[1]));
    QSignalSpy own1(pane, SIGNAL(openImage(QVariant,int)));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, tiles[2]->mapToScene({40, 40}).toPoint());
    QTRY_COMPARE(own1.count(), 1);
    QCOMPARE(own1.at(0).at(0).value<QJSValue>().toVariant().toList().size(), 1);
    // each kind of row's Download reaches the pane (for the window's saver), not the viewer:
    // a user's upload, the agent's own picture, an agent's picture in the main chat
    QSignalSpy saved(pane, SIGNAL(saveImage(QVariant)));
    QSignalSpy openedAfter(pane, SIGNAL(openImage(QVariant,int)));
    const QList<QPair<int, char>> rows{{0, 'a'}, {2, 'c'}, {4, 'e'}};
    for (int r = 0; r < rows.size(); ++r) {
        const int at = rows[r].first;
        const char sha = rows[r].second;
        QQuickItem *dl = itemsNamed(tiles[at], "attachmentDownload").value(0);
        QVERIFY(dl);
        QTest::mouseMove(&h.view, tiles[at]->mapToScene({tiles[at]->width() / 2, tiles[at]->height() / 2}).toPoint());
        QTRY_COMPARE(dl->property("opacity").toReal(), 1.0);
        h.click(dl);
        QTRY_COMPARE(saved.count(), r + 1);
        const QVariant item = saved.last().at(0);
        const QVariant m = item.userType() == qMetaTypeId<QJSValue>() ? item.value<QJSValue>().toVariant() : item;
        QCOMPARE(m.toMap().value("sha").toString(), QString(64, QChar(sha)));
    }
    QTest::qWait(400);
    QCOMPARE(openedAfter.count(), 0);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    h.shot("chatpane-pictures");
}

// A design canvas's artboard, drawn by its page as a PNG data: URL, goes on the clipboard as a
// picture and as a file of it (file managers paste only files), with the same bytes; anything
// that isn't a PNG is refused (the page's word is checked).
void SwitchboardTests::clipboardCopiesPicture() {
    TestPaths paths;
    QDir copied(Clipboard::copiedDir());
    copied.removeRecursively();
    Clipboard clipboard;
    QImage img(3, 2, QImage::Format_ARGB32);
    img.fill(QColor("#7aa2f7"));
    QByteArray png;
    QBuffer buf(&png);
    buf.open(QIODevice::WriteOnly);
    QVERIFY(img.save(&buf, "PNG"));
    const QString url = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
    QCOMPARE(clipboard.copyImage(url, "Shop #1 - A Home.png"), QString());
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    QVERIFY(m);
    QCOMPARE(m->data("image/png"), png);
    QVERIFY(!m->hasUrls()); // (some browsers would give a page the link and no picture)
    const QString file = copied.filePath("Shop #1 - A Home.png");
    QCOMPARE(QFileInfo(file).fileName(), QString("Shop #1 - A Home.png"));
    QCOMPARE(m->data("x-special/gnome-copied-files"), "copy\n" + QUrl::fromLocalFile(file).toEncoded());
    QVERIFY(m->data("x-special/gnome-copied-files").endsWith("/Shop%20%231%20-%20A%20Home.png"));
    QVERIFY(!m->formats().contains("text/plain")); // (a text field would paste the path)
    QFile f(file);
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), png);
    // the app's own composer attaches the file
    Backend backend("http://127.0.0.1:1");
    const QVariantList pasted = backend.pasteFiles();
    QCOMPARE(pasted.size(), 1);
    QCOMPARE(pasted.first().toMap().value("name").toString(), QString("Shop #1 - A Home.png"));

    // the files copied before are kept: the newest 20, two weeks at most
    auto put = [&](const QString &name, int daysAgo) {
        QFile old(copied.filePath(name));
        return old.open(QIODevice::WriteOnly) && old.write("x") == 1 && old.flush()
               && old.setFileTime(QDateTime::currentDateTime().addDays(-daysAgo), QFileDevice::FileModificationTime);
    };
    for (int i = 1; i <= 25; ++i)
        QVERIFY(put(QString("old %1.png").arg(i), 1 + i / 2));
    QCOMPARE(clipboard.copyImage(url, "B.png"), QString());
    QCOMPARE(copied.entryList(QDir::Files).size(), 20);
    QVERIFY(QFile::exists(copied.filePath("B.png")) && QFile::exists(file) && !QFile::exists(copied.filePath("old 25.png")));
    QVERIFY(put("old 1.png", 15));
    QCOMPARE(clipboard.copyImage(url, "B.png"), QString());
    QVERIFY(!QFile::exists(copied.filePath("old 1.png")));

    // no file could be written: the picture alone
    QVERIFY(copied.removeRecursively());
    QFile inTheWay(copied.path());
    QVERIFY(inTheWay.open(QIODevice::WriteOnly));
    QCOMPARE(clipboard.copyImage(url, "B.png"), QString());
    m = QGuiApplication::clipboard()->mimeData();
    QCOMPARE(m->data("image/png"), png);
    QCOMPARE(m->formats(), QStringList("image/png"));
    QCOMPARE(backend.pasteFiles().size(), 1);
    QVERIFY(inTheWay.remove());

    QVERIFY(!clipboard.copyImage("data:image/svg+xml;base64,PHN2Zy8+", "B.png").isEmpty());
    QVERIFY(!clipboard.copyImage("data:image/png;base64,bm90IGEgcG5n", "B.png").isEmpty());
    QVERIFY(!clipboard.copyImage("hello", "B.png").isEmpty());
}
