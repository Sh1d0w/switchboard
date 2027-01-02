#include "switchboard_tests.h"
#include "../src/downloads.h"

// The downloads the user asked for (src/downloads.h), on a clock the test moves: what a moment is
// (250 ms, 5 s, 3 s) is asked of that clock, and the rest waits for a request or a signal.
struct SwitchboardTests::DownloadsBench {
    TempCache cache;
    QTemporaryDir folder;
    VideoHost host;
    Backend b{host.url()};
    Downloads &d = *b.m_downloads;
    qint64 clock = 0;
    bool front = true;
    QByteArray bytes;
    QString sha;
    QSignalSpy told{&d, &Downloads::told};

    explicit DownloadsBench(char fill) {
        b.m_baseChecked = true;
        b.m_downloadDir = folder.path();
        d.ticks = false;
        d.now = [this] { return clock; };
        d.inFront = [this] { return front; };
        bytes = QByteArray(900 * 1024, Qt::Uninitialized);
        for (int i = 0; i < bytes.size(); ++i)
            bytes[i] = char((i * 7 + i / 300 + fill) & 0xff);
        sha = VideoHost::sha(bytes);
        host.blobs.insert(sha, bytes);
    }
    QVariantMap file(const QString &name) const { return {{"sha", sha}, {"name", name}, {"size", bytes.size()}}; }
    QVariantMap state(const QString &name, const QString &kind = "File") { return d.state(kind, sha, name); }
    QString phase(const QString &name, const QString &kind = "File") { return state(name, kind).value("phase").toString(); }
    void pass(int ms) { clock += ms; d.tick(); }
    // the first n bytes are here, and the state says so
    bool came(const QString &name, qint64 n, const QString &kind = "File") {
        return QTest::qWaitFor([&] { d.tick(); return state(name, kind).value("received").toLongLong() == n; }, 5000);
    }
    QStringList saved() const { return QDir(folder.path()).entryList(QDir::Files, QDir::Name); }
    QByteArray read(const QString &name) const {
        QFile f(folder.filePath(name));
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    }
};

// A file the app doesn't open: one request however often it is clicked, its states on the way,
// then one copy in Downloads under its own name; a later click shows its folder.
void SwitchboardTests::downloadSavesOnce() {
    DownloadsBench t('a');
    const QString name = "release 2.4.apk", key = "File:" + t.sha;
    QDesktopServices::setUrlHandler("file", this, "opened");
    const auto unhandle = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
    m_opened.clear();
    QCOMPARE(t.phase(name), QString());
    t.d.shows(key, true);
    t.host.blobHold = 300 * 1024;
    t.d.start("File", t.file(name));
    t.d.start("File", t.file(name));
    QCOMPARE(t.phase(name), QString("running"));
    QCOMPARE(t.state(name).value("opened").toBool(), false);
    QVERIFY(t.came(name, 300 * 1024));
    t.pass(250);
    QCOMPARE(t.state(name).value("opened").toBool(), true);
    QCOMPARE(t.state(name).value("total").toLongLong(), qint64(t.bytes.size()));
    QVERIFY(t.saved().isEmpty());
    t.host.letGo();
    QTRY_COMPARE(t.phase(name), QString("done"));
    QCOMPARE(t.host.count("GET", "/blobs/"), 1);
    QCOMPARE(t.saved(), QStringList{name});
    QCOMPARE(t.read(name), t.bytes);
    QCOMPARE(t.state(name).value("recent").toBool(), true);
    QCOMPARE(t.told.count(), 0); // (its row says it)
    QVERIFY(m_opened.isEmpty());
    t.d.start("File", t.file(name));
    QCOMPARE(m_opened, QList<QUrl>{QUrl::fromLocalFile(t.folder.path())});
    // the Download button knows it too
    t.d.start("Save", t.file(name));
    QCOMPARE(t.told.count(), 1);
    QCOMPARE(t.told.at(0).at(0).toString(), name + " is in Downloads already");
    QCOMPARE(t.saved(), QStringList{name});
    QCOMPARE(t.host.count("GET", "/blobs/"), 1);
    // remembered by the next run of the app, until the file goes
    {
        Backend again(t.host.url());
        QCOMPARE(again.m_downloads->state("File", t.sha, name).value("phase").toString(), QString("done"));
        QVERIFY(QFile::remove(t.folder.filePath(name)));
        QCOMPARE(again.m_downloads->state("File", t.sha, name).value("phase").toString(), QString());
    }
    // (a row on screen hears of it when the user is back)
    QSignalSpy changed(&t.d, &Downloads::changed);
    t.d.returned();
    QVERIFY(changed.contains(QVariantList{key}));
    QCOMPARE(t.phase(name), QString());
    t.d.start("File", t.file(name));
    QTRY_COMPARE(t.saved(), QStringList{name});
    QCOMPARE(t.host.count("GET", "/blobs/"), 1); // (from the cache)
}

// Stop keeps what came, Resume asks for the rest only, in this run of the app or the next; the
// second click of a double click doesn't stop what the first one started.
void SwitchboardTests::downloadStopsAndResumes() {
    DownloadsBench t('b');
    const QString name = "mapping.zip", key = "File:" + t.sha;
    t.d.shows(key, true);
    t.host.blobHold = 300 * 1024;
    t.d.start("File", t.file(name));
    QVERIFY(t.came(name, 300 * 1024));
    t.clock = 400;
    t.d.stop(key);
    QCOMPARE(t.phase(name), QString("running"));
    t.clock = 500;
    t.d.stop(key);
    QCOMPARE(t.phase(name), QString("stopped"));
    QCOMPARE(t.state(name).value("received").toLongLong(), 300 * 1024);
    {
        Backend again(t.host.url());
        const QVariantMap s = again.m_downloads->state("File", t.sha, name);
        QCOMPARE(s.value("phase").toString(), QString("stopped"));
        QCOMPARE(s.value("received").toLongLong(), 300 * 1024);
        QCOMPARE(s.value("total").toLongLong(), qint64(t.bytes.size()));
    }
    t.d.act(key);
    QTRY_COMPARE(t.phase(name), QString("done"));
    QCOMPARE(t.host.log.last().headers.value("range"), QByteArray("bytes=307200-"));
    QCOMPARE(t.read(name), t.bytes);
    QCOMPARE(t.told.count(), 0);
}

// No byte for 5 s: waiting, not failed. A dropped line: it goes on by itself from what is here.
// (A preview that isn't a download the user asked for still fails at once: videoBlobs tests.)
void SwitchboardTests::downloadWaitsAndGoesOn() {
    DownloadsBench t('c');
    const QString name = "disk.img", key = "File:" + t.sha;
    t.d.shows(key, true);
    t.host.blobHold = 300 * 1024;
    t.d.start("File", t.file(name));
    QVERIFY(t.came(name, 300 * 1024));
    t.pass(4999);
    QCOMPARE(t.phase(name), QString("running"));
    t.pass(1);
    QCOMPARE(t.phase(name), QString("waiting"));
    QCOMPARE(t.state(name).value("perSecond").toLongLong(), 0);
    t.host.held->abort();
    QTRY_COMPARE_WITH_TIMEOUT(t.phase(name), QString("done"), 10000);
    QCOMPARE(t.host.count("GET", "/blobs/"), 2);
    QCOMPARE(t.host.log.last().headers.value("range"), QByteArray("bytes=307200-"));
    QCOMPARE(t.read(name), t.bytes);
}

// Bytes that come right after others are counted though nothing follows them (a line that stalls).
void SwitchboardTests::downloadCountsTheLastBytes() {
    DownloadsBench t('h');
    const QString name = "disk.img";
    t.host.blobHold = 300 * 1024;
    t.d.start("File", t.file(name));
    QVERIFY(t.came(name, 300 * 1024));
    for (int i = 1; i <= 5; ++i) {
        t.host.held->write(t.host.heldRest.left(1024));
        t.host.heldRest.remove(0, 1024);
        QVERIFY(t.came(name, (300 + i) * 1024));
    }
    t.host.letGo();
    QTRY_COMPARE(t.phase(name), QString("done"));
    QCOMPARE(t.read(name), t.bytes);
}

// Why it failed in words: gone for good has no Resume; what isn't on screen is told in a toast.
void SwitchboardTests::downloadFailures() {
    DownloadsBench t('d');
    const QString name = "gone.apk", key = "File:" + t.sha;
    t.host.blobs.clear();
    t.d.shows(key, true);
    t.d.start("File", t.file(name));
    QTRY_COMPARE(t.phase(name), QString("failed"));
    QCOMPARE(t.state(name).value("why").toString(), QString("No longer on the server"));
    QCOMPARE(t.state(name).value("resumable").toBool(), false);
    QCOMPARE(t.told.count(), 0);
    t.d.shows(key, false);
    t.d.start("File", t.file(name));
    QTRY_COMPARE(t.told.count(), 1);
    QCOMPARE(t.told.at(0).at(0).toString(), QString("Couldn't download gone.apk: No longer on the server"));
    QCOMPARE(t.told.at(0).at(1).toString(), QString());
    // it can't be written to the place picked: said, and it can be tried again
    t.host.blobs.insert(t.sha, t.bytes);
    t.d.saveAs(t.file(name), t.folder.filePath("no such folder/gone.apk"));
    QTRY_COMPARE(t.told.count(), 2);
    QVERIFY(t.told.at(1).at(0).toString().startsWith("Couldn't download gone.apk: Couldn't save it"));
    QCOMPARE(t.told.at(1).at(1).toString(), QString("Resume"));
    QVERIFY(t.saved().isEmpty());
}

// A file the app opens opens by itself only within 3 s and with its row on screen; else its row,
// or a toast, offers it. With the user elsewhere the toast waits for them.
void SwitchboardTests::downloadOpensOnlyWhenQuick() {
    DownloadsBench t('e');
    const QString name = "crashes.csv", key = "File:" + t.sha;
    QDesktopServices::setUrlHandler("file", this, "opened");
    const auto unhandle = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
    const QString cached = Backend::blobPath(t.sha, name);
    auto run = [&](int ms) {
        m_opened.clear();
        QFile::remove(cached);
        t.host.blobHold = 1024;
        t.d.start("File", t.file(name));
        if (!t.came(name, 1024))
            return false;
        t.pass(ms);
        t.host.letGo();
        return QTest::qWaitFor([&] { return t.phase(name) == "done"; }, 5000);
    };
    t.d.shows(key, true);
    QVERIFY(run(2999));
    QCOMPARE(m_opened, QList<QUrl>{QUrl::fromLocalFile(cached)});
    QVERIFY(t.saved().isEmpty()); // (opened from the cache, as before)
    QVERIFY(run(3000));
    QVERIFY(m_opened.isEmpty());
    QCOMPARE(t.state(name).value("recent").toBool(), true);
    t.d.start("File", t.file(name)); // (its Open)
    QCOMPARE(m_opened.size(), 1);
    QCOMPARE(t.told.count(), 0);
    t.d.shows(key, false);
    QCOMPARE(t.state(name).value("recent").toBool(), false);
    t.front = false;
    t.d.shows(key, true); // (quick and its row shown, but the user is in another app)
    QVERIFY(run(100));
    QVERIFY(m_opened.isEmpty());
    QCOMPARE(t.told.count(), 0);
    t.front = true;
    t.d.returned();
    QCOMPARE(t.told.count(), 1);
    QCOMPARE(t.told.at(0).at(0).toString(), QString("Downloaded crashes.csv"));
    QCOMPARE(t.told.at(0).at(1).toString(), QString("Open"));
}

// The same content under two names is one download: the second row goes on with what came for the
// first, opens its copy without a request, and never opens one whose name isn't safe to open.
void SwitchboardTests::downloadUnderTwoNamesIsOne() {
    DownloadsBench t('g');
    const QString name = "report.csv", twin = "report-copy.csv", key = "File:" + t.sha;
    QDesktopServices::setUrlHandler("file", this, "opened");
    const auto unhandle = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
    m_opened.clear();
    t.d.shows(key, true);
    t.host.blobHold = 300 * 1024;
    t.d.start("File", t.file(name));
    QVERIFY(t.came(name, 300 * 1024));
    t.clock = 5000;
    t.d.stop(key);
    t.d.start("File", t.file(twin));
    QTRY_COMPARE(t.phase(twin), QString("done"));
    QCOMPARE(t.host.count("GET", "/blobs/"), 2);
    QCOMPARE(t.host.log.last().headers.value("range"), QByteArray("bytes=307200-"));
    m_opened.clear();
    t.d.start("File", t.file(twin));
    const QString copy = Backend::blobPath(t.sha, twin);
    QCOMPARE(t.phase("report.html"), QString()); // (not in Downloads yet: still offered)
    QCOMPARE(m_opened, QList<QUrl>{QUrl::fromLocalFile(copy)});
    Backend again(t.host.url());
    QCOMPARE(again.m_downloads->state("File", t.sha, twin).value("here").toBool(), true);
    QCOMPARE(t.host.count("GET", "/blobs/"), 2);
    QCOMPARE(QFileInfo(copy).dir().entryList({t.sha + "-*"}, QDir::Files).size(), 1);
    // (saved by the other name's row: this one shows the folder, and says so)
    QCOMPARE(again.m_downloads->state("File", t.sha, twin).value("opensHere").toBool(), true);
    QSettings().setValue("downloads/saved/" + t.sha, copy);
    QCOMPARE(again.m_downloads->state("File", t.sha, twin).value("opensHere").toBool(), false);
    QSettings().remove("downloads/saved/" + t.sha);
    QVERIFY(QFile::rename(copy, Backend::blobPath(t.sha, "report.html")));
    QCOMPARE(again.m_downloads->state("File", t.sha, twin).value("here").toBool(), false);
}

// Resumed from the row that names it otherwise, it ends as that name says: saved, or opened.
void SwitchboardTests::downloadResumesUnderTheNameClicked() {
    DownloadsBench t('i');
    const QString csv = "page.csv", html = "page.html", key = "File:" + t.sha;
    QDesktopServices::setUrlHandler("file", this, "opened");
    const auto unhandle = qScopeGuard([] { QDesktopServices::unsetUrlHandler("file"); });
    m_opened.clear();
    t.d.shows(key, true);
    auto half = [&](const QString &name) {
        t.host.blobHold = 300 * 1024;
        t.d.start("File", t.file(name));
        const bool here = t.came(name, 300 * 1024);
        t.clock += 1000;
        t.d.stop(key);
        return here;
    };
    QVERIFY(half(csv));
    t.d.start("File", t.file(html));
    QTRY_COMPARE(t.phase(html), QString("done"));
    QCOMPARE(t.saved(), QStringList{html});
    QCOMPARE(t.read(html), t.bytes);
    QCOMPARE(t.host.log.last().headers.value("range"), QByteArray("bytes=307200-"));
    QVERIFY(m_opened.isEmpty());
    // the other way round: what is opened never has the unsafe name
    QVERIFY(QFile::remove(t.folder.filePath(html)) && QFile::remove(Backend::blobPath(t.sha, html)));
    QVERIFY(half(html));
    t.d.start("File", t.file(csv));
    QTRY_COMPARE(m_opened, QList<QUrl>{QUrl::fromLocalFile(Backend::blobPath(t.sha, csv))});
    QVERIFY(t.saved().isEmpty());
    QCOMPARE(t.host.log.last().headers.value("range"), QByteArray("bytes=307200-"));
    QCOMPARE(t.host.count("GET", "/blobs/"), 4);
}

// An agent's name can't lead out of Downloads, nor replace what is there.
void SwitchboardTests::downloadNamesAreSafe() {
    DownloadsBench t('f');
    QCOMPARE(Backend::attachmentFileName("../../.bashrc"), QString("bashrc"));
    QCOMPARE(Backend::attachmentFileName("Makefile"), QString("Makefile"));
    QCOMPARE(Backend::attachmentFileName("site.tar.gz"), QString("site.tar.gz"));
    QCOMPARE(Backend::attachmentFileName("nul.zip"), QString("nul_.zip"));
    QCOMPARE(Backend::attachmentFileName("..."), QString("file"));
    // (an id that is no blob's is never looked for, nor remembered)
    t.d.start("File", {{"sha", "../../x"}, {"name", "a.txt"}});
    t.d.saveAs({{"sha", "../../x"}, {"name", "a.txt"}}, t.folder.filePath("a.txt"));
    QVERIFY(t.d.m_runs.isEmpty() && t.d.m_items.isEmpty());
    QFile mine(t.folder.filePath("x.desktop"));
    QVERIFY(mine.open(QIODevice::WriteOnly) && mine.write("mine") == 4);
    mine.close();
    QFile browsers(t.folder.filePath("x (2).desktop.part"));
    QVERIFY(browsers.open(QIODevice::WriteOnly) && browsers.write("half") == 4);
    browsers.close();
    t.d.start("File", t.file("../x.desktop"));
    QTRY_COMPARE(t.saved(), (QStringList{"x (2).desktop", "x (2).desktop.part", "x.desktop"}));
    QCOMPARE(t.read("x (2).desktop.part"), QByteArray("half"));
    QCOMPARE(t.read("x.desktop"), QByteArray("mine"));
    QTRY_COMPARE(t.phase("../x.desktop"), QString("done"));
    QVERIFY(!(QFile::permissions(t.folder.filePath("x (2).desktop")) & QFileDevice::ExeOwner));
}

// An SVG is a file, not a picture: its extension stays. A copy the app's end cut short is cleared.
void SwitchboardTests::downloadKeepsAnSvgsName() {
    DownloadsBench t('j');
    QVariantMap svg = t.file("logo.svg");
    svg["mime"] = "image/svg+xml";
    t.d.start("File", svg);
    QTRY_COMPARE(t.saved(), QStringList{"logo.svg"});
    QTRY_COMPARE(t.phase("logo.svg"), QString("done"));
    QFile half(t.folder.filePath("big.zip.0123abcd.part"));
    QVERIFY(half.open(QIODevice::WriteOnly) && half.setFileTime(QDateTime::currentDateTime().addSecs(-3600), QFileDevice::FileModificationTime));
    half.close();
    QSettings().setValue("downloads/copying/0123abcd", half.fileName());
    Backend again(t.host.url());
    QCOMPARE(t.saved(), QStringList{"logo.svg"});
}

// The row in the chat: it opens into its progress, its buttons stop it and go on, it ends with
// the file's own button.
void SwitchboardTests::fileRowShowsItsDownload() {
    TempCache cache;
    VideoHost host;
    QByteArray bytes(900 * 1024, 'r');
    const QString sha = VideoHost::sha(bytes), key = "File:" + sha;
    host.blobs.insert(sha, bytes);
    QTemporaryDir folder;
    AppHarness h(host.url(), "dark", 760, 420);
    h.backend.m_baseChecked = true;
    h.backend.m_downloadDir = folder.path();
    Downloads &d = *h.backend.m_downloads;
    qint64 clock = 0;
    d.ticks = false;
    d.now = [&] { return clock; };
    d.inFront = [] { return true; };
    QVERIFY2(h.load(QString(R"(Rectangle { color: Ui.bg
            AttachmentGrid { x: 20; y: 20; alignLeft: true; maxWidth: 560
                items: [{ sha: "%1", name: "storefront-2.4.0-release.apk", mime: "application/zip", size: %2 }] } })").arg(sha).arg(bytes.size()).toUtf8()),
             qPrintable(h.warnings.join("\n")));
    QQuickItem *row = itemsNamed(h.view.contentItem(), "fileDownload").value(0);
    QVERIFY(row);
    auto text = [&](const char *name) {
        QQuickItem *i = itemsNamed(row, name).value(0);
        return i && i->isVisible() ? i->property("text").toString() : QString();
    };
    QCOMPARE(text("fileStatus"), QString("APK · 900 KB"));
    const qreal closed = row->height();
    host.blobHold = 450 * 1024;
    h.click(row);
    QTRY_COMPARE(host.count("GET", "/blobs/"), 1);
    QQuickItem *fill = itemsNamed(row, "fileBarFill").value(0);
    QVERIFY(fill);
    QCOMPARE(fill->width(), fill->parentItem()->width()); // (the size isn't known yet)
    QTRY_VERIFY((d.tick(), d.state("File", sha, "storefront-2.4.0-release.apk").value("received").toLongLong() == 450 * 1024));
    QVERIFY(fill->width() <= fill->parentItem()->width() * 0.5 + 0.5); // (it grows from nothing)
    QTRY_COMPARE(fill->width(), fill->parentItem()->width() * 0.5);
    QCOMPARE(row->property("open").toBool(), false);
    clock = 1000;
    d.tick();
    QTRY_VERIFY(row->height() > closed + 30);
    QCOMPARE(text("filePercent"), QString("50%"));
    QCOMPARE(text("fileStatus"), QString("Downloading"));
    QCOMPARE(text("fileSizes"), QString("450 of 900 KB"));
    clock = 7000;
    d.tick();
    QCOMPARE(text("fileStatus"), QString("Waiting for the connection"));
    QCOMPARE(text("filePace"), QString("trying again by itself"));
    h.click(itemsNamed(row, "fileStop").value(0));
    QTRY_COMPARE(text("fileStatus"), QString("Stopped"));
    QCOMPARE(text("fileSizes"), QString("450 of 900 KB kept"));
    h.click(itemsNamed(row, "fileResume").value(0));
    QTRY_COMPARE(text("fileStatus"), QString("900 KB, in Downloads"));
    QCOMPARE(text("fileOpen"), QString("Show in folder"));
    QCOMPARE(host.count("GET", "/blobs/"), 2);
    QCOMPARE(QDir(folder.path()).entryList(QDir::Files), QStringList{"storefront-2.4.0-release.apk"});
    h.shot("file-row-done");
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// A big document: its card shows the preview's download where the first page goes, with Stop and
// Resume, then the page. One request for it, whoever asks.
void SwitchboardTests::documentCardShowsItsDownload() {
    TempCache cache;
    VideoHost host;
    const QByteArray pdf = tinyPdf({QSizeF(612, 792), QSizeF(612, 792)});
    const QString sha = VideoHost::sha(pdf);
    host.blobs.insert(sha, pdf);
    AppHarness h(host.url(), "dark", 760, 560);
    h.backend.m_baseChecked = true;
    Downloads &d = *h.backend.m_downloads;
    qint64 clock = 0;
    d.ticks = false;
    d.now = [&] { return clock; };
    d.inFront = [] { return true; };
    QVERIFY2(h.load(QString(R"(Rectangle { color: Ui.bg
            DocumentCard { x: 20; y: 20; objectName: "card"; file: ({ sha: "%1", name: "guidelines.pdf", mime: "application/pdf", size: 35127296,
                preview: { state: "ready", sha: "%1", pages: 2, unit: "page", size: 35127296 } }) } })").arg(sha).toUtf8()), qPrintable(h.warnings.join("\n")));
    auto *card = qobject_cast<QQuickItem *>(h.find("card"));
    auto phase = [&] { return card->property("phase").toString(); };
    QCOMPARE(phase(), QString("big"));
    host.blobHold = pdf.size() / 2;
    h.click(itemsNamed(card, "documentThumb").value(0));
    QTRY_VERIFY((d.tick(), d.state("Pages", sha, "guidelines.pdf").value("received").toLongLong() == pdf.size() / 2));
    QCOMPARE(phase(), QString("big"));
    clock = 1000;
    d.tick();
    QCOMPARE(phase(), QString("coming"));
    QCOMPARE(itemsNamed(card, "documentFacts").value(0)->property("text").toString(), QString("2 pages · PDF · 33.5 MB"));
    QQuickItem *button = itemsNamed(card, "documentComingButton").value(0);
    QCOMPARE(button->property("text").toString(), QString("Stop"));
    h.click(button);
    QTRY_COMPARE(itemsNamed(card, "documentComingState").value(0)->property("text").toString(), QString("Stopped"));
    QCOMPARE(button->property("text").toString(), QString("Resume"));
    h.click(button);
    QTRY_COMPARE_WITH_TIMEOUT(phase(), QString("ready"), 8000);
    QCOMPARE(host.count("GET", "/blobs/"), 2);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}
