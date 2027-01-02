#include "switchboard_tests.h"

#include <QVideoFrame>
#include <QVideoSink>
#include <atomic>

// ---------- video review: notes, uploads, blobs, the viewer ----------

// The notes file (format 2: marks) and the message, byte for byte as the shared fixture (both
// apps and the docs use it: tests/video-notes). The message says marks as places, never as
// shapes.
void SwitchboardTests::videoNotesFixture() {
    QFile jf(VIDEO_NOTES "/video-notes.sbnotes.json"), tf(VIDEO_NOTES "/video-notes.txt");
    QVERIFY(jf.open(QIODevice::ReadOnly) && tf.open(QIODevice::ReadOnly));
    const QByteArray wantJson = jf.readAll(), wantText = tf.readAll();
    const QVariantMap file = QJsonDocument::fromJson(wantJson).toVariant().toMap();
    QVariantMap meta = file;
    meta.remove("notes");
    meta.remove("sbnotes");
    meta["artifact"] = file.value("artifact");
    // the notes as the viewer keeps them (its own fields too, in any order, a little off the grid)
    QVariantList notes;
    for (const QVariant &v : file.value("notes").toList()) {
        QVariantMap n = v.toMap();
        n.remove("n");
        n["uid"] = "n" + QString::number(notes.size());
        n["thumb"] = "file:///x.jpg";
        n["mentions"] = QVariantList();
        n["at"] = n.value("at").toDouble() + 0.004; // (the grid puts it back)
        notes << n;
    }
    const QVariantList clean = VideoReview::cleanNotes(notes, meta.value("duration").toDouble(), meta.value("fps").toDouble());
    QCOMPARE(VideoReview::notesJson(meta, clean), wantJson);
    QCOMPARE(VideoReview::message(meta, clean).toUtf8(), wantText);
    // the same notes kept before marks (shapes: a circle, an arrow, a box, a point) go out alike
    QVariantList kept;
    for (QVariant v : notes) {
        QVariantMap n = v.toMap();
        const QString mark = n.take("mark").toString();
        const QVariant area = n.take("area"), point = n.take("point");
        const int i = int(kept.size());
        n["shape"] = mark == "area" ? QVariant(i == 0 ? "circle" : "box") : mark == "point" ? QVariant(i == 2 ? "arrow" : "point") : QVariant();
        n["box"] = area;
        n["tail"] = i == 2 ? QVariant(QVariantList{0.42, 0.62}) : QVariant();
        n["tip"] = i == 2 ? point : QVariant();
        n["point"] = i == 2 ? QVariant() : point;
        kept << n;
    }
    const QVariantList cleanKept = VideoReview::cleanNotes(kept, meta.value("duration").toDouble(), meta.value("fps").toDouble());
    QCOMPARE(VideoReview::notesJson(meta, cleanKept), wantJson);
    QCOMPARE(VideoReview::message(meta, cleanKept).toUtf8(), wantText);
    QCOMPARE(VideoReview::fileName("ar_a7f3c210d4", 3), QString("review-a7f3c210-v3.sbnotes.json"));
    Backend b("http://127.0.0.1:1");
    QCOMPARE(b.videoNotesText(meta, notes).toUtf8(), wantText);
    // one change: singular
    QVERIFY(VideoReview::message(meta, clean.mid(0, 1)).startsWith("Review of [Thank you, Wikimedia India](artifact:ar_a7f3c210d4) v3: 1 change\n"));
    // (each note's head says where; the note's own words may ask for a shape, the head never does)
    for (const QString &line : QString::fromUtf8(wantText).split('\n'))
        if (QRegularExpression("^\\d+\\. ").match(line).hasMatch())
            QVERIFY2(!line.contains(QRegularExpression("arrow|circle|box", QRegularExpression::CaseInsensitiveOption)), qPrintable(line));
}

// What goes in is made safe: times on the grid and in the video, marks in the frame, the
// text trimmed and capped, empty notes dropped, at most 50. A note kept before marks (a shape)
// goes out as the mark it was: a box or a circle the area it covered, an arrow its tip.
void SwitchboardTests::videoNotesClean() {
    using namespace VideoReview;
    QVariantMap n = cleanNote({{"at", -3}, {"to", 99.0}, {"mark", "area"}, {"area", QVariantList{-0.2, 0.5, 2.0, 0.7}}, {"text", "  a\r\nb\rc  "}}, 4, 10, 30);
    QCOMPARE(n.value("n").toInt(), 4);
    QCOMPARE(n.value("at").toDouble(), 0.0);
    QCOMPARE(n.value("to").toDouble(), 10.0);
    QCOMPARE(n.value("mark").toString(), QString("area"));
    QCOMPARE(n.value("area").toList(), (QVariantList{0.0, 0.5, 1.0, 0.5}));
    QCOMPARE(n.value("text").toString(), QString("a\nb\nc"));
    QVERIFY(n.value("point").isNull() && !n.contains("shape") && !n.contains("box") && !n.contains("tail") && !n.contains("tip"));
    // to before at: no range; an unknown mark, or one without its place: none
    n = cleanNote({{"at", 5}, {"to", 4}, {"mark", "star"}, {"area", QVariantList{0, 0, 1, 1}}, {"text", "x"}}, 1, 10, 30);
    QVERIFY(n.value("to").isNull() && n.value("mark").isNull() && n.value("area").isNull());
    n = cleanNote({{"at", 1}, {"mark", "point"}, {"point", QVariantList{0.1}}, {"text", "x"}}, 1, 10, 30);
    QVERIFY(n.value("mark").isNull() && n.value("point").isNull());
    n = cleanNote({{"at", 1.017}, {"mark", "point"}, {"point", QVariantList{1.5, 0.33333}}, {"text", "x"}}, 1, 10, 30);
    QCOMPARE(n.value("at").toDouble(), 1.033); // frame 31 (1.017 * 30 = 30.5 rounds up)
    QCOMPARE(n.value("point").toList(), (QVariantList{1.0, 0.333}));
    // notes kept before marks: their shapes read as the marks they were
    n = cleanNote({{"at", 9.1}, {"shape", "arrow"}, {"tail", QVariantList{0.42, 0.62}}, {"tip", QVariantList{0.59, 0.31}}, {"text", "circle this whole row"}}, 1, 20, 30);
    QCOMPARE(n.value("mark").toString(), QString("point"));
    QCOMPARE(n.value("point").toList(), (QVariantList{0.59, 0.31}));
    QCOMPARE(markWords(n), QString("the user pointed at 59% from the left, 31% from the top"));
    for (const char *shape : {"box", "circle"}) {
        n = cleanNote({{"at", 1}, {"shape", shape}, {"box", QVariantList{0.4, 0.2, 0.38, 0.15}}, {"tail", QVariant()}, {"text", "x"}}, 1, 20, 30);
        QCOMPARE(n.value("mark").toString(), QString("area"));
        QCOMPARE(n.value("area").toList(), (QVariantList{0.4, 0.2, 0.38, 0.15}));
        QCOMPARE(markWords(n), QString("the user marked an area 40–78% from the left, 20–35% from the top"));
    }
    n = cleanNote({{"at", 1}, {"shape", "arrow"}, {"tail", QVariantList{0.1, 0.1}}, {"text", "x"}}, 1, 20, 30); // (no tip: no mark)
    QVERIFY(n.value("mark").isNull());
    // the words never name a shape
    for (const QVariantMap &m : {QVariantMap{{"mark", "point"}, {"point", QVariantList{0.5, 0.5}}}, QVariantMap{{"mark", "area"}, {"area", QVariantList{0.1, 0.1, 0.2, 0.2}}}})
        QVERIFY(!markWords(m).contains(QRegularExpression("arrow|circle|box")));
    // the text's cap, never half a surrogate pair
    QString longText = QString(1999, 'a') + QString::fromUtf8("\xF0\x9F\x98\x80");
    QCOMPARE(cleanNote({{"at", 0}, {"text", longText}}, 1, 10).value("text").toString().size(), 1999);
    QVariantList many;
    for (int i = 0; i < 60; ++i)
        many << QVariantMap{{"at", i * 0.1}, {"text", i == 3 ? "   " : "note"}};
    const QVariantList clean = cleanNotes(many, 10, 30);
    QCOMPARE(clean.size(), 50);
    QCOMPARE(clean.last().toMap().value("n").toInt(), 50);
    QCOMPARE(clean.at(3).toMap().value("at").toDouble(), 0.4); // (the blank one dropped, the numbers follow)
    // the clock: tenths under an hour, h:mm:ss from one
    QCOMPARE(clock(0), QString("0:00.0"));
    QCOMPARE(clock(62.367), QString("1:02.4"));
    QCOMPARE(clock(59.96), QString("1:00.0"));
    QCOMPARE(clock(3725.4), QString("1:02:05"));
}

// A large file goes up in chunks, from the server's offset after every hiccup: a torn PATCH
// (half of it landed), a 409, a swept upload (once: a new one from 0); the bytes on the
// server are the file's; cancel deletes the upload.
void SwitchboardTests::chunkedUploadResumes() {
    const QList<int> delays = ChunkedUpload::retryDelays;
    const int later = ChunkedUpload::laterDelay;
    ChunkedUpload::retryDelays = {20, 20, 20, 20};
    ChunkedUpload::laterDelay = 20;
    auto restore = qScopeGuard([&] { ChunkedUpload::retryDelays = delays; ChunkedUpload::laterDelay = later; });
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    QTemporaryDir dir;
    QByteArray bytes(1300 * 1024, Qt::Uninitialized);
    for (int i = 0; i < bytes.size(); ++i)
        bytes[i] = char((i * 131 + i / 977) & 0xff);
    QFile f(dir.path() + "/big.mp4");
    QVERIFY(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size());
    f.close();
    auto send = [&b](const QString &m, const QString &p, const QByteArray &body, int t, ChunkedUpload::Done d) { return b.sendRaw(m, p, body, t, std::move(d)); };

    host.tearAt = 2;
    host.mismatchAt = 4;
    {
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        QStringList states;
        QObject::connect(&up, &ChunkedUpload::changed, &up, [&] {
            const QString s = up.info().value("state").toString();
            if (states.isEmpty() || states.last() != s)
                states << s;
        });
        up.start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 15000);
        QCOMPARE(done.first().at(0).toString(), QString());
        QCOMPARE(done.first().at(1).toMap().value("sha").toString(), VideoHost::sha(bytes));
        QCOMPARE(host.part, bytes);
        QVERIFY(states.contains("waiting")); // (the torn one: it waited, asked, went on)
        QCOMPARE(states.last(), QString("done"));
        QVERIFY(host.count("GET", "/uploads/up_") >= 1);
        QCOMPARE(host.ids, 1);
        QCOMPARE(up.info().value("sent").toDouble(), double(bytes.size()));
    }
    // swept on the way: once from the start with a new upload, which works
    host.tearAt = host.mismatchAt = -1;
    host.patches = 0;
    host.sweptAt = 2;
    {
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 15000);
        QCOMPARE(done.first().at(0).toString(), QString());
        QCOMPARE(host.ids, 3);
        QCOMPARE(host.part, bytes);
    }
    // refused: the chip says why
    host.failCreate = 413;
    {
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toString(), QString("Too large (max 4 GB)"));
    }
    QCOMPARE(ChunkedUpload::refusal(507, 0), QString("Not enough disk space on the server"));
    // a stalled chunk (503) is a hiccup: it goes on; no room (507) mid-way is final
    host.failCreate = 0;
    host.patches = 0;
    host.failPatchAt = 2;
    host.failPatch = 503;
    {
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 15000);
        QCOMPARE(done.first().at(0).toString(), QString());
        QCOMPARE(host.part, bytes);
    }
    host.patches = 0;
    host.failPatch = 507;
    {
        const int gets = host.count("GET", "/uploads/up_");
        const int deletes = host.count("DELETE", "/uploads/up_");
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toString(), QString("Not enough disk space on the server"));
        QCOMPARE(up.state(), ChunkedUpload::State::Failed);
        QTest::qWait(100); // (no retry follows)
        QCOMPARE(host.count("GET", "/uploads/up_"), gets);
        QCOMPARE(host.patches, 2);
        QTRY_COMPARE(host.count("DELETE", "/uploads/up_"), deletes + 1); // (cancelled: its room is what ran out)
    }
    host.failPatchAt = -1;
    host.failCreate = 507; // (on create too: final, not retried)
    {
        const int creates = host.count("POST", "/threads/th_1/uploads");
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE(done.size(), 1);
        QCOMPARE(done.first().at(0).toString(), QString("Not enough disk space on the server"));
        QTest::qWait(100);
        QCOMPARE(host.count("POST", "/threads/th_1/uploads"), creates + 1); // (one create, no retry)
    }
    // cancelled half-way: the request stops and the upload is deleted
    host.failCreate = 0;
    host.sweptAt = -1;
    host.patches = 0;
    {
        const int deletes = host.count("DELETE", "/uploads/up_"); // (the 507 above cancelled one)
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        QObject::connect(&up, &ChunkedUpload::changed, &up, [&] {
            if (up.offset() > 0 && up.state() == ChunkedUpload::State::Sending)
                up.cancel();
        });
        up.start();
        QTRY_COMPARE(host.count("DELETE", "/uploads/up_"), deletes + 1);
        QCOMPARE(up.state(), ChunkedUpload::State::Cancelled);
        QVERIFY(host.part.isEmpty());
        QCOMPARE(done.size(), 0);
    }
    // another request still writes the upload (409 with the offset the chunk began at): it
    // waits and asks, it doesn't send the chunk again and again
    host.patches = 0;
    host.busyAt = 2;
    {
        const int gets = host.count("GET", "/uploads/up_");
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        QStringList states;
        QObject::connect(&up, &ChunkedUpload::changed, &up, [&] { states << up.info().value("state").toString(); });
        up.start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 15000);
        QCOMPARE(done.first().at(0).toString(), QString());
        QCOMPARE(host.part, bytes);
        QVERIFY(states.contains("waiting"));
        QCOMPARE(host.count("GET", "/uploads/up_"), gets + 1);
        QCOMPARE(host.patches, int((bytes.size() + host.chunk - 1) / host.chunk) + 1); // (the refused one, once more)
    }
    // a complete still running (409 without an offset): asked again after a wait, not a failure
    host.busyAt = -1;
    host.patches = 0;
    host.completeBusy = 2;
    {
        const int completes = host.count("POST", "/uploads/up_");
        const int deletes = host.count("DELETE", "/uploads/up_");
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 15000);
        QCOMPARE(done.first().at(0).toString(), QString());
        QCOMPARE(done.first().at(1).toMap().value("sha").toString(), VideoHost::sha(bytes));
        QCOMPARE(host.count("POST", "/uploads/up_"), completes + 3);
        QCOMPARE(host.count("DELETE", "/uploads/up_"), deletes);
    }
    // the upload (or its chat) gone at complete (404): final, no second upload from the start
    host.completeBusy = 0;
    host.completeGone = true;
    {
        const int made = host.ids;
        ChunkedUpload up("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        QSignalSpy done(&up, &ChunkedUpload::finished);
        up.start();
        QTRY_COMPARE_WITH_TIMEOUT(done.size(), 1, 15000);
        QCOMPARE(done.first().at(0).toString(), QString("Upload failed"));
        QTest::qWait(100);
        QCOMPARE(host.ids, made + 1);
    }
    host.completeGone = false;
    host.patches = 0;
    // cancelled while the create is on its way (the chip's x at once): the upload the server
    // made meanwhile is deleted when its answer comes, though the upload object is gone
    {
        const int deletes = host.count("DELETE", "/uploads/up_");
        const int made = host.ids;
        auto *up = new ChunkedUpload("/threads/th_1", f.fileName(), "big.mp4", bytes.size(), 4LL << 30, send);
        up->start();
        up->cancel();
        delete up;
        QTRY_COMPARE(host.count("DELETE", "/uploads/up_"), deletes + 1);
        QCOMPARE(host.ids, made + 1);
        QVERIFY(host.id.isEmpty()); // (it was the one just made)
        QCOMPARE(host.patches, 0);
    }
}

// The limits come from the server; an older one (404) keeps the old limits and the one POST,
// and so does a reply that isn't a whole answer. A large file on a new server goes in chunks.
void SwitchboardTests::uploadLimitsAndRoute() {
    VideoHost host;
    host.limits = false;
    Backend b(host.url());
    b.m_baseChecked = true;
    QSignalSpy changed(&b, &Backend::uploadLimitsChanged);
    b.loadUploadLimits();
    QTRY_COMPARE(host.count("GET", "/uploads/limits"), 1);
    QTest::qWait(50);
    QCOMPARE(b.uploadLimits(), Backend::olderServerLimits());
    QVERIFY(!b.uploadLimits().value("chunked").toBool());
    host.limits = true;
    b.loadUploadLimits();
    QTRY_VERIFY(b.uploadLimits().value("chunked").toBool());
    QCOMPARE(b.uploadLimits().value("max_file").toDouble(), 4294967296.0);
    QCOMPARE(b.uploadLimits().value("chunk").toDouble(), double(host.chunk));
    // a large file: create, chunks, complete (and the chip hears where it is)
    QTemporaryDir dir;
    QFile f(dir.path() + "/raw.mp4");
    QVERIFY(f.open(QIODevice::WriteOnly));
    const QByteArray block(1024 * 1024, 'v');
    for (int i = 0; i < 21; ++i)
        f.write(block);
    f.close();
    host.chunk = 8 * 1024 * 1024;
    b.loadUploadLimits();
    QTRY_COMPARE(b.uploadLimits().value("chunk").toDouble(), double(8 * 1024 * 1024));
    QJSEngine js;
    b.setEngine(&js);
    js.evaluate("var states = []; var got = null; function progress(p, i) { if (i && states[states.length - 1] !== i.state) states.push(i.state) }"
                "function done(e, ref) { got = { e: e, ref: ref } }");
    b.uploadAttachment("/threads/th_1", QUrl::fromLocalFile(f.fileName()).toString(), "raw.mp4", js.evaluate("progress"), js.evaluate("done"));
    QTRY_VERIFY_WITH_TIMEOUT(!js.evaluate("got").isNull(), 20000);
    QVERIFY2(js.evaluate("got.e").isNull(), qPrintable(js.evaluate("got.e").toString()));
    QCOMPARE(js.evaluate("got.ref.sha").toString(), VideoHost::sha(host.part));
    QCOMPARE(host.count("PATCH", "/uploads/"), 3);
    QCOMPARE(host.count("POST", "/threads/th_1/attachments"), 0);
    QVERIFY(js.evaluate("states.join(',')").toString().contains("sending"));
    // the same file on an older server: the one POST
    host.limits = false;
    b.loadUploadLimits();
    QTRY_VERIFY(!b.uploadLimits().value("chunked").toBool());
    js.evaluate("got = null");
    b.uploadAttachment("/threads/th_1", QUrl::fromLocalFile(f.fileName()).toString(), "raw.mp4", js.evaluate("progress"), js.evaluate("done"));
    QTRY_VERIFY_WITH_TIMEOUT(!js.evaluate("got").isNull(), 20000);
    QCOMPARE(host.count("POST", "/threads/th_1/attachments"), 1);
    QCOMPARE(host.attachment.size(), 21 * 1024 * 1024);
    b.setEngine(nullptr);
}

// A preview that stopped half-way goes on from where its part ends (Range), and two
// viewers asking for it share one download.
void SwitchboardTests::blobFetchResumes() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    QByteArray video(900 * 1024, Qt::Uninitialized);
    for (int i = 0; i < video.size(); ++i)
        video[i] = char((i * 7 + i / 300) & 0xff);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobCut = 300 * 1024;
    struct Got { bool done = false; QString path, error; };
    qint64 seen = 0;
    auto fetch = [&](Got *got) {
        b.cacheBlob(sha, "v.mp4", [got](const QString &path) { *got = {true, path, {}}; }, [got](const QString &why) { *got = {true, {}, why}; },
                    [&seen](qint64 received, qint64) { seen = received; });
    };
    Got one, two, three;
    fetch(&one);
    QTRY_VERIFY(one.done);
    QVERIFY(!one.error.isEmpty()); // (cut off)
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments";
    const QFileInfo part(dir + "/" + sha + "-v.mp4.part");
    QVERIFY(part.exists());
    QVERIFY(part.size() > 0 && part.size() <= 300 * 1024);
    const qint64 had = part.size();
    fetch(&two);
    fetch(&three);
    QTRY_VERIFY(two.done && three.done);
    QCOMPARE(two.error, QString());
    QCOMPARE(two.path, three.path);
    QCOMPARE(host.count("GET", "/blobs/"), 2); // (one more, for both)
    QCOMPARE(host.log.last().headers.value("range"), "bytes=" + QByteArray::number(had) + "-");
    QFile out(two.path);
    QVERIFY(out.open(QIODevice::ReadOnly));
    QCOMPARE(out.readAll(), video);
    QVERIFY(!QFile::exists(part.filePath()));
    QCOMPARE(seen, video.size());
}

static QByteArray blobOf(int size) {
    QByteArray b(size, Qt::Uninitialized);
    for (int i = 0; i < size; ++i)
        b[i] = char((i * 7 + i / 300) & 0xff);
    return b;
}
static QString cachedAt(const QString &sha, const QString &name) {
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments/" + sha + "-" + name;
}
static QByteArray bytesOf(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}
// Reads as a player does: on a thread of its own, waiting for what isn't here.
struct StreamRead {
    QByteArray got;
    std::atomic<bool> done{false};
    std::unique_ptr<QThread> thread;
    StreamRead(BlobStream *s, qint64 at, int size) {
        thread.reset(QThread::create([this, s, at, size] {
            s->seek(at);
            while (got.size() < size) {
                const QByteArray b = s->read(size - got.size());
                if (b.isEmpty())
                    break;
                got += b;
            }
            done = true;
        }));
        thread->start();
    }
    ~StreamRead() { thread->wait(); }
};

// A blob read while it downloads: what is here at once, a jump ahead of the transfer fetched
// first (another request), then the gap; the file on disk is the whole of it.
void SwitchboardTests::blobStreamJumpsAhead() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray video = blobOf(3 * 1024 * 1024);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobHold = 300 * 1024;
    QDir().mkpath(QFileInfo(cachedAt(sha, "v.mp4")).path());
    QFile stale(cachedAt(sha, "v.mp4") + ".sparse"); // (the app was killed in the middle of one)
    QVERIFY(stale.open(QIODevice::WriteOnly) && stale.write("junk") == 4);
    stale.close();
    std::shared_ptr<BlobParts> parts;
    QString path;
    b.cacheBlob(sha, "v.mp4", [&](const QString &p) { path = p; }, [](const QString &) {}, nullptr, b.newBlobHandle(),
                [&](const std::shared_ptr<BlobParts> &p) { parts = p; });
    QVERIFY(parts);
    QTRY_COMPARE(parts->total(), video.size());
    QVERIFY(!QFile::exists(stale.fileName()));
    BlobStream stream(parts), other(parts);
    {
        StreamRead start(&stream, 0, 200 * 1024);
        QTRY_VERIFY(start.done);
        QCOMPARE(start.got, video.left(200 * 1024));
        QCOMPARE(host.count("GET", "/blobs/"), 1);
        host.blobHold = 100 * 1024;
        StreamRead jump(&stream, 2'500'000, 1000);
        QTRY_VERIFY(jump.done);
        QCOMPARE(jump.got, video.mid(2'500'000, 1000));
    }
    QCOMPARE(host.count("GET", "/blobs/"), 2);
    QCOMPARE(host.log.last().headers.value("range"), QByteArray("bytes=2500000-"));
    QVERIFY(QFile::exists(stale.fileName())); // (it has a gap: no file the next download could go on from)
    QVERIFY(path.isEmpty());
    // a read aborted while it waits ends (the player's threads are joined next)
    {
        host.blobHold = 0;
        StreamRead stuck(&other, video.size() - 10, 10);
        QTRY_VERIFY(other.state().waiting >= 0);
        other.abort();
        QTRY_VERIFY(stuck.done);
        QVERIFY(stuck.got.isEmpty());
    }
    host.letGo();
    QTRY_VERIFY(!path.isEmpty());
    QCOMPARE(bytesOf(path), video);
    QVERIFY(!QFile::exists(stale.fileName()) && !QFile::exists(path + ".part"));
    StreamRead end(&stream, video.size() - 100, 1000); // (it reads on from the same file)
    QTRY_VERIFY(end.done);
    QCOMPARE(end.got, video.right(100));
}

// A dropped connection while a video plays: the download goes on by itself, and the read that
// waits gets its bytes. One the server refuses is final.
void SwitchboardTests::blobStreamSurvivesADrop() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray video = blobOf(900 * 1024);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobCut = 300 * 1024;
    std::shared_ptr<BlobParts> parts;
    QString path, error;
    b.cacheBlob(sha, "v.mp4", [&](const QString &p) { path = p; }, [&](const QString &why) { error = why; }, nullptr, b.newBlobHandle(),
                [&](const std::shared_ptr<BlobParts> &p) { parts = p; });
    QTRY_COMPARE(parts->total(), video.size());
    BlobStream stream(parts);
    StreamRead read(&stream, 400 * 1024, 1000);
    QTRY_VERIFY(read.done);
    QCOMPARE(read.got, video.mid(400 * 1024, 1000));
    QTRY_VERIFY(!path.isEmpty());
    QCOMPARE(error, QString());
    QCOMPARE(bytesOf(path), video);

    std::shared_ptr<BlobParts> gone;
    b.cacheBlob(QString(64, 'f'), "v.mp4", [](const QString &) {}, [&](const QString &why) { error = why; }, nullptr, b.newBlobHandle(),
                [&](const std::shared_ptr<BlobParts> &p) { gone = p; });
    BlobStream none(gone);
    StreamRead waits(&none, 0, 10);
    QTRY_COMPARE(error, QString("the server no longer has it"));
    none.abort(); // (it waits until then)
    QTRY_VERIFY(waits.done);
    QVERIFY(waits.got.isEmpty());
    QCOMPARE(host.count("GET", "/blobs/" + QString(64, 'f')), 1);
}

// Nobody waits any more, with a gap in what came: its first part is kept, and the next download
// goes on from there.
void SwitchboardTests::blobPutAsideKeepsItsStart() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray video = blobOf(2 * 1024 * 1024);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobHold = 300 * 1024;
    std::shared_ptr<BlobParts> parts;
    const int handle = b.newBlobHandle();
    b.cacheBlob(sha, "v.mp4", [](const QString &) {}, [](const QString &) {}, nullptr, handle,
                [&](const std::shared_ptr<BlobParts> &p) { parts = p; });
    QTRY_COMPARE(parts->received(), 300 * 1024);
    host.blobHold = 50 * 1024;
    {
        BlobStream stream(parts);
        StreamRead jump(&stream, 1'500'000, 1000);
        QTRY_VERIFY(jump.done);
    }
    QCOMPARE(parts->spans().size(), 2);
    QCOMPARE(parts->spans().at(0).toPointF().y(), double(300 * 1024) / video.size());
    QVERIFY(b.cancelBlobFetch(handle));
    QVERIFY(!b.cancelBlobFetch(handle));
    const QString path = cachedAt(sha, "v.mp4");
    QCOMPARE(bytesOf(path + ".part"), video.left(300 * 1024));
    QVERIFY(!QFile::exists(path + ".sparse"));
    QString done;
    b.cacheBlob(sha, "v.mp4", [&](const QString &p) { done = p; });
    QTRY_COMPARE(done, path);
    QCOMPARE(host.log.last().headers.value("range"), "bytes=" + QByteArray::number(300 * 1024) + "-");
    QCOMPARE(bytesOf(path), video);
}

// The rest won't come, with a gap in what did, while a player has it: it reads on past the gap.
void SwitchboardTests::blobLostKeepsWhatAPlayerReads() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray video = blobOf(2 * 1024 * 1024);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobHold = 300 * 1024;
    std::shared_ptr<BlobParts> parts;
    b.cacheBlob(sha, "v.mp4", [](const QString &) {}, [](const QString &) {}, nullptr, b.newBlobHandle(),
                [&](const std::shared_ptr<BlobParts> &p) { parts = p; });
    QTRY_COMPARE(parts->received(), 300 * 1024);
    host.blobHold = 50 * 1024;
    BlobStream stream(parts);
    {
        StreamRead jump(&stream, 1'500'000, 1000);
        QTRY_VERIFY(jump.done);
    }
    QTRY_COMPARE(parts->received(), 350 * 1024);
    const QString path = cachedAt(sha, "v.mp4");
    b.endBlobJob(path, "lost");
    StreamRead past(&stream, 1'520'000, 1000);
    QTRY_VERIFY(past.done);
    QCOMPARE(past.got, video.mid(1'520'000, 1000));
    // another download of it goes on from the first part, beside that player
    QString done;
    b.cacheBlob(sha, "v.mp4", [&](const QString &p) { done = p; });
    QTRY_COMPARE(done, path);
    QCOMPARE(host.log.last().headers.value("range"), "bytes=" + QByteArray::number(300 * 1024) + "-");
    QCOMPARE(bytesOf(path), video);
    StreamRead still(&stream, 1'520'000, 1000);
    QTRY_VERIFY(still.done);
    QCOMPARE(still.got, video.mid(1'520'000, 1000));
    QVERIFY(!QFile::exists(path + ".sparse"));
}

// A server that ignores Range and a line that drops at the same place: the tries run out,
// though each brings bytes (the same ones).
void SwitchboardTests::blobTriesRunOutWithoutProgress() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    host.blobRanges = false;
    const QByteArray video = blobOf(900 * 1024);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobCut = 300 * 1024;
    std::shared_ptr<BlobParts> parts;
    QString error;
    b.cacheBlob(sha, "v.mp4", [](const QString &) {}, [&](const QString &why) { error = why; }, nullptr, b.newBlobHandle(),
                [&](const std::shared_ptr<BlobParts> &p) { parts = p; });
    QTRY_COMPARE(parts->received(), 300 * 1024);
    host.blobHold = 300 * 1024;
    QTRY_COMPARE(host.count("GET", "/blobs/"), 2);
    QTRY_COMPARE(b.m_blobJobs.value(cachedAt(sha, "v.mp4"))->got, 300 * 1024);
    b.m_blobJobs.value(cachedAt(sha, "v.mp4"))->tries = 4; // (the last one)
    host.held->abort();
    QTRY_VERIFY(!error.isEmpty());
    QCOMPARE(host.count("GET", "/blobs/"), 2);
}

// A server (or a proxy before it) that ignores Range: the file comes whole, from its start, and
// a read far ahead waits for it instead of asking again and again.
void SwitchboardTests::blobServerWithoutRanges() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    host.blobRanges = false;
    const QByteArray video = blobOf(2 * 1024 * 1024);
    const QString sha = VideoHost::sha(video);
    host.blobs.insert(sha, video);
    host.blobHold = 300 * 1024;
    std::shared_ptr<BlobParts> parts;
    QString path;
    b.cacheBlob(sha, "v.mp4", [&](const QString &p) { path = p; }, [](const QString &) {}, nullptr, b.newBlobHandle(),
                [&](const std::shared_ptr<BlobParts> &p) { parts = p; });
    QTRY_COMPARE(parts->received(), 300 * 1024);
    BlobStream stream(parts);
    StreamRead jump(&stream, 1'500'000, 1000);
    QTRY_VERIFY(jump.done);
    QCOMPARE(jump.got, video.mid(1'500'000, 1000));
    QTRY_VERIFY(!path.isEmpty());
    QCOMPARE(bytesOf(path), video);
    QCOMPARE(host.count("GET", "/blobs/"), 2);
}

// A real clip shows its first frame with a third of the file here, waits (still "running") when
// it has played that, goes on once more comes, and lets go of the stream at once, whatever the
// media backend waits for.
void SwitchboardTests::blobPlayerPlaysWhileItComes() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray clip = bytesOf(FIXTURES "/clip.mp4");
    QVERIFY(clip.size() > 200'000);
    const QString sha = VideoHost::sha(clip);
    host.blobs.insert(sha, clip);
    host.blobHold = clip.size() / 3;
    QVideoSink sink;
    BlobPlayer player;
    QSignalSpy failed(&player, &BlobPlayer::failed);
    player.setBlobs(&b);
    player.setVideoOutput(&sink);
    player.setVideo(Backend::videoUrl(sha, "clip.mp4"));
    player.play();
    QTRY_VERIFY(player.pictured());
    QVERIFY(player.running());
    QCOMPARE(player.total(), double(clip.size()));
    QVERIFY(player.received() < clip.size());
    QTRY_VERIFY_WITH_TIMEOUT(player.waiting(), 15000);
    QVERIFY(player.running());
    QCOMPARE(player.playbackState(), QMediaPlayer::PausedState);
    // it goes on from the frame that stood there (its clock had run on without one)
    qint64 wentOn = -1;
    const qint64 stoodAt = sink.videoFrame().startTime() / 1000;
    connect(&player, &BlobPlayer::waitingChanged, &player, [&] { wentOn = player.position(); }, Qt::SingleShotConnection);
    host.letGo();
    QTRY_VERIFY(wentOn >= 0);
    QCOMPARE(wentOn, stoodAt);
    QTRY_VERIFY_WITH_TIMEOUT(player.position() > stoodAt + 500, 15000);
    QTRY_VERIFY(!player.waiting());
    QCOMPARE(host.count("GET", "/blobs/"), 1);
    QTRY_VERIFY(QFile::exists(cachedAt(sha, "clip.mp4")));
    QCOMPARE(failed.count(), 0);

    // another one, taken away while a read waits
    QFile::remove(cachedAt(sha, "clip.mp4"));
    host.blobHold = clip.size() / 3;
    player.setVideo(QUrl());
    player.setVideo(Backend::videoUrl(sha, "clip.mp4"));
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(player.waiting() && player.pictured(), 15000);
    player.pause(); // (by the user: it doesn't start by itself)
    QVERIFY(!player.running() && !player.waiting());
    player.play();
    QVERIFY(player.running());
    player.setVideo(QUrl()); // (would never return: the server sends no more)
    QVERIFY(!player.running() && !player.waiting() && !player.pictured());
    QVERIFY(b.m_blobJobs.isEmpty()); // (nobody waits for it any more)
    QCOMPARE(failed.count(), 0);
}

// The rest won't come any more: what is here plays first, then it says why. One that waits
// already says it at once.
void SwitchboardTests::blobPlayerPlaysWhatCameOfALostOne() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray clip = bytesOf(FIXTURES "/clip.mp4");
    const QString sha = VideoHost::sha(clip);
    host.blobs.insert(sha, clip);
    host.blobHold = clip.size() / 3;
    QVideoSink sink;
    BlobPlayer player;
    QSignalSpy failed(&player, &BlobPlayer::failed);
    player.setBlobs(&b);
    player.setVideoOutput(&sink);
    player.setVideo(Backend::videoUrl(sha, "clip.mp4"));
    player.play();
    QTRY_VERIFY(player.pictured());
    qint64 shown = 0;
    connect(&sink, &QVideoSink::videoFrameChanged, &player, [&](const QVideoFrame &f) { shown = std::max(shown, f.startTime() / 1000); });
    b.endBlobJob(cachedAt(sha, "clip.mp4"), "lost");
    QTRY_COMPARE_WITH_TIMEOUT(failed.count(), 1, 15000);
    QCOMPARE(failed.at(0).at(0).toString(), QString("lost"));
    QCOMPARE(failed.at(0).at(1).toBool(), true);
    QVERIFY2(shown > 500, qPrintable(QString::number(shown)));
    QVERIFY(!player.running() && !player.waiting() && !player.pictured());

    host.blobHold = 1000; // (of the rest: what came is kept)
    player.play();
    QTRY_VERIFY_WITH_TIMEOUT(player.waiting() && player.pictured(), 15000);
    b.endBlobJob(cachedAt(sha, "clip.mp4"), "lost again");
    QTRY_COMPARE(failed.count(), 2);
    QCOMPARE(failed.at(1).at(0).toString(), QString("lost again"));
}

void SwitchboardTests::blobPlayerSaysWhyItFailed() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    BlobPlayer player;
    QSignalSpy failed(&player, &BlobPlayer::failed);
    player.setBlobs(&b);
    const QString sha(64, 'e');
    player.setVideo(Backend::videoUrl(sha, "gone.mp4"));
    player.play();
    QTRY_COMPARE(failed.count(), 1);
    QCOMPARE(failed.at(0).at(0).toString(), QString("the server no longer has it"));
    QCOMPARE(failed.at(0).at(1).toBool(), true);
    QVERIFY(!player.running());
    // there now, but no video: tried again, and it says that
    host.blobs.insert(sha, QByteArray(5000, 'x'));
    player.play();
    QTRY_COMPARE(failed.count(), 2);
    QCOMPARE(failed.at(1).at(1).toBool(), false);
}

// A start still queued for the last video must not begin this one without its size.
void SwitchboardTests::blobPlayerWaitsForTheSize() {
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray clip = bytesOf(FIXTURES "/clip.mp4");
    const QString sha = VideoHost::sha(clip);
    host.blobs.insert(sha, clip);
    host.blobHold = clip.size() / 3;
    BlobPlayer player;
    player.setBlobs(&b);
    player.setVideo(Backend::videoUrl(sha, "clip.mp4"));
    QVERIFY(player.m_parts && player.m_parts->total() < 0);
    player.startStream();
    QVERIFY(!player.m_stream);
    QTRY_VERIFY(player.m_stream);
    QCOMPARE(player.m_stream->size(), clip.size());
}

// Letting go of a stream says "stopped", which must not start the timer that reads it again.
void SwitchboardTests::blobPlayerRestsOnceItLetsGo_data() {
    QTest::addColumn<bool>("whole");
    QTest::addColumn<bool>("playing");
    QTest::addColumn<QString>("how");
    for (const char *how : {"clear", "next", "stop", "fail"})
        for (const bool whole : {true, false})
            for (const bool playing : {true, false})
                if (!whole || qstrcmp(how, "stop")) // (a whole one keeps its stream when stopped)
                    QTest::addRow("%s-%s-%s", how, whole ? "whole" : "part", playing ? "playing" : "paused") << whole << playing << QString(how);
}

void SwitchboardTests::blobPlayerRestsOnceItLetsGo() {
    QFETCH(bool, whole);
    QFETCH(bool, playing);
    QFETCH(QString, how);
    TempCache cache;
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    const QByteArray clip = bytesOf(FIXTURES "/clip.mp4");
    const QString sha = VideoHost::sha(clip);
    host.blobs.insert(sha, clip);
    host.blobHold = clip.size() / 3;
    QVideoSink sink;
    BlobPlayer player;
    QSignalSpy failed(&player, &BlobPlayer::failed);
    player.setBlobs(&b);
    player.setVideoOutput(&sink);
    player.setVideo(Backend::videoUrl(sha, "clip.mp4"));
    player.play();
    QTRY_VERIFY(player.pictured());
    if (!playing)
        player.pause();
    if (whole) {
        host.letGo();
        QTRY_VERIFY(QFile::exists(cachedAt(sha, "clip.mp4")));
        QTRY_VERIFY(!player.m_tick.isActive()); // (all of it is here: nothing to watch)
    }
    QVERIFY(player.m_stream);
    QCOMPARE(player.running(), playing);

    if (how == "clear") {
        player.setVideo(QUrl());
    } else if (how == "next") {
        player.setVideo(Backend::videoUrl(QString(64, 'e'), "gone.mp4"));
    } else if (how == "stop") {
        player.stop();
    } else {
        player.giveUp("broken", false);
        QTRY_COMPARE(failed.count(), 1);
    }
    QVERIFY(!player.m_stream);
    QVERIFY(!player.m_tick.isActive());
    QVERIFY(!player.running() && !player.waiting() && !player.pictured());
}

// The viewer closed on a video that came while it was open.
void SwitchboardTests::videoViewerClosesWithAVideoLoaded() {
    TempCache cache;
    VideoHost host;
    const QByteArray clip = bytesOf(FIXTURES "/clip.mp4");
    const QString sha = VideoHost::sha(clip);
    host.blobs.insert(sha, clip);
    host.blobHold = clip.size() / 3; // (it plays from the stream, not from the whole file)
    QmlHarness h(1280, 820, host.url());
    h.backend.m_baseChecked = true;
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nItem { VideoViewer { objectName: \"vv\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *vv = h.find("vv");
    QVERIFY(vv);
    const QJsonObject man{{"sbvideo", 1}, {"duration", 12}, {"width", 160}, {"height", 90}, {"fps", 15},
                          {"review", QJsonObject{{"sha", sha}, {"size", clip.size()}, {"width", 160}, {"height", 90}}},
                          {"poster", QJsonObject{{"sha", QString(64, '3')}, {"w", 160}, {"h", 90}}}};
    const QVariantMap art{{"id", "ar_0123456789"}, {"version", 1}, {"latest", 1}, {"title", "Clip"}, {"kind", "video"},
                          {"content", QString::fromUtf8(QJsonDocument(man).toJson())}};
    QMetaObject::invokeMethod(vv, "show", Q_ARG(QVariant, art));
    auto *player = h.eval(vv, "stage.player").value<BlobPlayer *>();
    QVERIFY(player);
    QTRY_VERIFY(player->m_stream);
    host.letGo(); // (before its picture: the seek for it waits for the rest when the reader is stuck)
    QTRY_VERIFY(player->pictured());
    QTRY_VERIFY(QFile::exists(cachedAt(sha, "Clip-v1-preview.mp4")));
    QTRY_VERIFY(!player->m_tick.isActive());
    QVERIFY(player->m_stream);
    QTRY_VERIFY(vv->property("opened").toBool());
    auto *x = qobject_cast<QQuickItem *>(h.find("videoClose"));
    QVERIFY(x);
    h.click(x);
    QTRY_VERIFY(!vv->property("visible").toBool());
    QVERIFY(!player->m_stream);
    QVERIFY(!player->m_tick.isActive());
    QVERIFY(!player->pictured());
}

// The cache keeps the files used last, within its limit, and none unused for two weeks.
void SwitchboardTests::attachmentCacheHasALimit() {
    TempCache cache;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments";
    QDir().mkpath(dir);
    const auto put = [&dir](const QString &name, int days) {
        QFile f(dir + "/" + name);
        QVERIFY(f.open(QIODevice::WriteOnly) && f.write(QByteArray(1000, 'x')) == 1000 && f.flush());
        f.setFileTime(QDateTime::currentDateTime().addDays(-days), QFileDevice::FileModificationTime);
        f.setFileTime(QDateTime::currentDateTime().addDays(-days), QFileDevice::FileAccessTime);
    };
    put("old", 20);
    put("third", 3);
    put("first", 1);
    put("second", 2);
    Backend::pruneCache();
    QCOMPARE(QDir(dir).entryList(QDir::Files, QDir::Name), (QStringList{"first", "second", "third"}));
    Backend::pruneCache(2500);
    QCOMPARE(QDir(dir).entryList(QDir::Files, QDir::Name), (QStringList{"first", "second"}));
}

// Notes are kept per artifact on this computer: a new app reads them back; the drafts count
// for the card; a thumbnail no note names goes; removing the artifact removes them all.
void SwitchboardTests::videoNotesStore() {
    Backend b("http://127.0.0.1:1");
    const QString dir = Backend::videoNotesDir();
    QDir(dir).removeRecursively();
    QVERIFY(!b.setVideoNotes("../x", {}).isEmpty());
    QCOMPARE(b.videoNotes("../x"), QVariantMap());
    QDir().mkpath(dir + "/ar_0123456789");
    for (const char *t : {"a", "b"}) {
        QFile j(dir + "/ar_0123456789/" + t + ".jpg");
        QVERIFY(j.open(QIODevice::WriteOnly));
    }
    const QString thumbA = QUrl::fromLocalFile(dir + "/ar_0123456789/a.jpg").toString();
    const QVariantMap notes{{"drafts", QVariantMap{{"3", QVariantList{QVariantMap{{"at", 1.0}, {"text", "x"}, {"thumb", thumbA}},
                                                                      QVariantMap{{"at", 2.0}, {"text", "y"}}}},
                                                   {"2", QVariantList{QVariantMap{{"at", 0.5}, {"text", "z"}}}}}},
                            {"sent", QVariantMap{{"1", QVariantList{QVariantMap{{"at", 1.0}, {"notes", QVariantList{}}}}}}},
                            {"removed", QVariantMap{{"text", "gone"}}}};
    QSignalSpy rev(&b, &Backend::videoNotesChanged);
    QCOMPARE(b.setVideoNotes("ar_0123456789", notes), QString());
    QCOMPARE(rev.size(), 1);
    QVERIFY(QFile::exists(dir + "/ar_0123456789/a.jpg"));
    QVERIFY(!QFile::exists(dir + "/ar_0123456789/b.jpg"));
    QCOMPARE(b.videoDraftCount("ar_0123456789"), 3);
    Backend again("http://127.0.0.1:1");
    const QVariantMap back = again.videoNotes("ar_0123456789");
    QCOMPARE(back.value("drafts").toMap().value("3").toList().size(), 2);
    QVERIFY(!back.contains("removed")); // (an Undo isn't offered again after a restart)
    QCOMPARE(again.videoDraftCount("ar_0123456789"), 3);
    again.removeVideoNotes("ar_0123456789");
    QVERIFY(!QFile::exists(dir + "/ar_0123456789.json"));
    QVERIFY(!QDir(dir + "/ar_0123456789").exists());
    QCOMPARE(again.videoDraftCount("ar_0123456789"), 0);
}

// Send: the notes file through the small route, then the message that names it, with the
// mentions and the client id; nothing for no notes.
void SwitchboardTests::sendVideoNotesPosts() {
    VideoHost host;
    Backend b(host.url());
    b.m_baseChecked = true;
    QFile jf(VIDEO_NOTES "/video-notes.sbnotes.json"), tf(VIDEO_NOTES "/video-notes.txt");
    QVERIFY(jf.open(QIODevice::ReadOnly) && tf.open(QIODevice::ReadOnly));
    const QByteArray wantJson = jf.readAll(), wantText = tf.readAll();
    const QVariantMap file = QJsonDocument::fromJson(wantJson).toVariant().toMap();
    QVariantMap meta = file;
    meta.remove("notes");
    QJSEngine js;
    b.setEngine(&js);
    js.evaluate("var got = undefined; function done(e) { got = e }");
    // (a mention goes when the text holds it: "@opus" isn't in these notes, "the" is no token)
    const QVariantList mentions{QVariantMap{{"model_id", "m1"}, {"text", "@opus"}}, QVariantMap{{"model_id", "m2"}, {"text", "the"}}};
    b.sendVideoNotes("th_9", meta, file.value("notes").toList(), mentions, "vr-abc", js.evaluate("done"));
    QTRY_VERIFY(!js.evaluate("got").isUndefined());
    QVERIFY(js.evaluate("got").isNull());
    QCOMPARE(host.attachment, wantJson);
    QCOMPARE(host.attachmentName, QString("review-a7f3c210-v3.sbnotes.json"));
    QCOMPARE(host.log.at(0).headers.value("content-type"), QByteArray("application/octet-stream"));
    QCOMPARE(host.message.value("text").toString().toUtf8(), wantText);
    QCOMPARE(host.message.value("client_id").toString(), QString("vr-abc"));
    QCOMPARE(host.message.value("grant").toObject(), (QJsonObject{{"push", false}, {"pr", false}}));
    const QJsonArray att = host.message.value("attachments").toArray();
    QCOMPARE(att.size(), 1);
    QCOMPARE(att.at(0).toObject().value("sha").toString(), VideoHost::sha(wantJson));
    QCOMPARE(att.at(0).toObject().value("name").toString(), QString("review-a7f3c210-v3.sbnotes.json"));
    QVERIFY(!host.message.contains("mentions"));
    QCOMPARE(host.log.size(), 2);
    // with a note that names a model: it goes with the message
    QVariantList withAt = file.value("notes").toList();
    QVariantMap first = withAt.first().toMap();
    first["text"] = "Ask @opus about this";
    withAt[0] = first;
    b.sendVideoNotes("th_9", meta, withAt, mentions, "vr-def", js.evaluate("done"));
    QTRY_COMPARE(host.log.size(), 4);
    QTRY_VERIFY(host.message.value("client_id").toString() == "vr-def");
    QCOMPARE(host.message.value("mentions").toArray(), (QJsonArray{QJsonObject{{"model_id", "m1"}, {"text", "@opus"}}}));
    js.evaluate("got = undefined");
    b.sendVideoNotes("th_9", meta, {QVariantMap{{"at", 1}, {"text", "  "}}}, {}, "vr-x", js.evaluate("done"));
    QTRY_VERIFY(!js.evaluate("got").isUndefined());
    QCOMPARE(js.evaluate("got").toString(), QString("Nothing to send."));
    QCOMPARE(host.log.size(), 4);
    b.setEngine(nullptr);
}

// The scrubber's arithmetic: time to place and back, clamped, and a drag in range mode marks
// a range rather than seeking.
void SwitchboardTests::videoScrubberMaths() {
    QmlHarness h(600, 120);
    QVERIFY2(h.load("import QtQuick\nItem { VideoScrubber { objectName: \"s\"; width: 512; height: 24; duration: 100\n"
                    " property var seeks: []; property var range: []\n"
                    " onSeek: (t, f) => seeks.push([t, f]); onRangeEdited: (a, b) => range = [a, b] } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *s = h.find("s");
    QCOMPARE(h.eval(s, "xAt(0)").toDouble(), 6.0);
    QCOMPARE(h.eval(s, "xAt(100)").toDouble(), 506.0);
    QCOMPARE(h.eval(s, "xAt(250)").toDouble(), 506.0);
    QCOMPARE(h.eval(s, "timeAt(256)").toDouble(), 50.0);
    QCOMPARE(h.eval(s, "timeAt(-40)").toDouble(), 0.0);
    auto *item = qobject_cast<QQuickItem *>(s);
    const QPoint mid = item->mapToScene(QPointF(256, 12)).toPoint();
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, mid);
    QTRY_VERIFY(h.eval(s, "seeks.length").toInt() >= 2);
    QCOMPARE(h.eval(s, "seeks[seeks.length - 1][0]").toDouble(), 50.0);
    QVERIFY(h.eval(s, "seeks[seeks.length - 1][1]").toBool()); // (the release: final)
    s->setProperty("rangeMode", true);
    const int before = h.eval(s, "seeks.length").toInt();
    QTest::mousePress(&h.view, Qt::LeftButton, {}, item->mapToScene(QPointF(106, 12)).toPoint());
    QTest::mouseMove(&h.view, item->mapToScene(QPointF(306, 12)).toPoint());
    QTest::mouseRelease(&h.view, Qt::LeftButton, {}, item->mapToScene(QPointF(306, 12)).toPoint());
    QCOMPARE(h.eval(s, "seeks.length").toInt(), before);
    QCOMPARE(h.eval(s, "range[0]").toDouble(), 20.0);
    QCOMPARE(h.eval(s, "range[1]").toDouble(), 60.0);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The viewer: the notes list keeps its order (a move renumbers), a removed note comes back
// with Undo, 50 notes are the most, single-key shortcuts don't fire while typing a note, the
// drafts are saved as they change, and an older version is preview-only and says so.
void SwitchboardTests::videoViewerNotes() {
    QmlHarness h(1280, 820);
    QDir(Backend::videoNotesDir()).removeRecursively();
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nItem { VideoViewer { objectName: \"vv\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *vv = h.find("vv");
    QVERIFY(vv);
    const QString man = R"({"sbvideo":1,"duration":84.633,"width":1920,"height":1080,"fps":30,)"
                        R"("file":{"sha":"1111111111111111111111111111111111111111111111111111111111111111","name":"t.mp4","mime":"video/mp4","size":38177938},)"
                        R"("review":{"sha":"2222222222222222222222222222222222222222222222222222222222222222","size":21004211,"width":1280,"height":720},)"
                        R"("poster":{"sha":"3333333333333333333333333333333333333333333333333333333333333333","w":1280,"h":720,"at":6.2},)"
                        R"("from_notes":{"version":2,"count":2},"changes":[{"n":1,"status":"done","at":19.6,"text":"Circle on the button."},)"
                        R"({"n":2,"status":"skipped","at":null,"text":"Could not remove the cup."}]})";
    const QVariantMap art{{"id", "ar_0123456789"}, {"version", 3}, {"latest", 3}, {"title", "Demo clip"}, {"kind", "video"}, {"content", man}};
    QMetaObject::invokeMethod(vv, "show", Q_ARG(QVariant, art));
    QTRY_VERIFY(vv->property("opened").toBool());
    QVERIFY(h.eval(vv, "fileKept").toBool());
    QVERIFY(h.texts().contains("What changed in version 3"));
    QVERIFY(h.texts().contains("Could not remove the cup."));
    // notes, as the viewer keeps them
    h.eval(vv, "drafts = [1, 2, 3].map(i => ({ uid: 'n' + i, at: i, to: null, mark: null, area: null, point: null, text: 'note ' + i, thumb: '', mentions: [] })); save()");
    QCOMPARE(h.backend.videoDraftCount("ar_0123456789"), 3);
    h.eval(vv, "moveNote(2, 0)");
    QCOMPARE(h.eval(vv, "drafts.map(n => n.text).join(',')").toString(), QString("note 3,note 1,note 2"));
    QTRY_VERIFY(h.texts().contains("note 3"));
    h.eval(vv, "removeNote(1)");
    QCOMPARE(h.eval(vv, "drafts.length").toInt(), 2);
    QCOMPARE(h.backend.videoDraftCount("ar_0123456789"), 2);
    QTRY_VERIFY(h.texts().contains("Note removed"));
    h.eval(vv, "undoRemove()");
    QCOMPARE(h.eval(vv, "drafts.map(n => n.text).join(',')").toString(), QString("note 3,note 1,note 2"));
    QCOMPARE(h.backend.videoDraftCount("ar_0123456789"), 3);
    for (const char *name : {"videoSpeedMenu", "videoDownloadMenu"}) {
        QObject *menu = h.find(name);
        QVERIFY2(menu, name);
        QMetaObject::invokeMethod(menu, "open");
        QTRY_VERIFY2(menu->property("opened").toBool(), name);
        pointerLightsRows(&h.view, menu);
        QMetaObject::invokeMethod(menu, "close");
        QTRY_VERIFY2(!menu->property("visible").toBool(), name);
    }
    // the send button counts the notes and names the chat (none here: it says so)
    QCOMPARE(h.eval(vv, "pendingCount").toInt(), 3);
    QVERIFY(h.texts().contains("No chat to send to"));
    // typing a note: k, f, m are letters, not shortcuts; Esc still works
    auto *field = qobject_cast<QQuickItem *>(h.find("videoNoteField"));
    QVERIFY(field);
    QVERIFY(!field->hasActiveFocus());
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, field->mapToScene(QPointF(field->width() - 4, field->height() / 2)).toPoint());
    QTRY_VERIFY(field->hasActiveFocus()); // (clicked at its right edge)
    h.type("kfm");
    QCOMPARE(field->property("text").toString(), QString("kfm"));
    QVERIFY(!vv->property("fullscreen").toBool());
    QCOMPARE(h.eval(vv, "pendingCount").toInt(), 4); // (the text not added yet counts)
    // Esc leaves the note (its text stays) and the viewer stays open; the note gives up its
    // focus for good, or the scope would hand it the keys again
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QVERIFY(vv->property("visible").toBool());
    QVERIFY(!field->hasActiveFocus());
    QVERIFY(!field->property("focus").toBool());
    QCOMPARE(field->property("text").toString(), QString("kfm"));
    // fullscreen takes the keys from the note; Esc, a real key, leaves it
    field->forceActiveFocus();
    h.eval(vv, "enterFullscreen()");
    QTRY_VERIFY(vv->property("fullscreen").toBool());
    QVERIFY(!field->hasActiveFocus());
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QTRY_VERIFY(!vv->property("fullscreen").toBool());
    QVERIFY(vv->property("visible").toBool());
    // 50 at most
    h.eval(vv, "drafts = Array.from({ length: 50 }, (_, i) => ({ uid: 'm' + i, at: i, to: null, mark: null, text: 'n' + i, thumb: '', mentions: [] })); previewUrl = 'file:///nothing.mp4'");
    QVERIFY(!h.eval(vv, "addNote()").toBool());
    QCOMPARE(h.eval(vv, "drafts.length").toInt(), 50);
    // an older version: preview only, said in the download menu and the banner
    h.eval(vv, "latest = 4");
    QVERIFY(!h.eval(vv, "newest").toBool());
    QTRY_VERIFY(h.texts().contains("Viewing an older version, newest is v4. Only the newest keeps its full-quality file."));
    h.eval(vv, "man = Object.assign({}, man, { file: null, file_removed: true })"); // (as retention leaves an older one)
    QVERIFY(!h.eval(vv, "fileKept").toBool());
    QObject *menu = h.find("videoDownloadMenu");
    QVERIFY(menu);
    const QVariantList rows = h.eval(menu, "rows").toList();
    QCOMPARE(rows.first().toMap().value("label").toString(), QString("Full-quality file no longer kept"));
    QVERIFY(rows.first().toMap().value("disabled").toBool());
    QCOMPARE(rows.at(1).toMap().value("key").toString(), QString("review"));
    QVERIFY(rows.at(1).toMap().value("label").toString().startsWith("Preview copy (720p"));
    QVERIFY(!h.eval(vv, "field.enabled").toBool()); // (notes go on the newest)
    // a newer version comes while it shows: a banner says so, nothing switches
    emit h.backend.eventReceived(streamEvent(900, "artifact", "th_1", {{"id", "ar_0123456789"}, {"version", 5}, {"action", "updated"}}));
    QTRY_VERIFY(h.texts().contains("Version 5 is ready"));
    QCOMPARE(h.eval(vv, "latest").toInt(), 5);
    QCOMPARE(h.eval(vv, "ver").toInt(), 3);
    emit h.backend.eventReceived(streamEvent(901, "artifact", "th_1", {{"id", "ar_other"}, {"version", 9}})); // (another artifact's)
    QCOMPARE(h.eval(vv, "latest").toInt(), 5);
    // Esc: closes it
    QMetaObject::invokeMethod(vv, "pressEscape");
    QTRY_VERIFY(!vv->property("visible").toBool());
    h.backend.removeVideoNotes("ar_0123456789");
    QStringList ours; // (a picture that can't load from the test's dead server is no fault)
    for (const QString &w : h.warnings)
        if (w.contains("Video") && !w.contains("QQuickImage") && !w.contains("QML Image"))
            ours << w;
    QVERIFY2(ours.isEmpty(), qPrintable(ours.join("\n")));
}

// The viewer's marks: Point (a click, or a drag that ends where the point goes) and Area (a
// drag), with their Lucide icons, keys P and A, Enter placing one on the stage; marks show
// where and the note field says so whenever it is empty. Notes kept before marks (arrow,
// circle, box) load as the marks they were. Pictures of the tool row in both themes
// (SB_SHOTS: video-viewer-marks-dark, -light).
void SwitchboardTests::videoViewerMarks() {
    for (const QString look : {QStringLiteral("dark"), QStringLiteral("light")}) {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(paletteToml(look));
        colors.close();
        Theme theme(dir.path());
        QmlHarness h(1280, 820);
        h.view.rootContext()->setContextProperty("theme", &theme);
        QDir(Backend::videoNotesDir()).removeRecursively();
        // a note kept before marks: an arrow (its tip is the point) and a circle (the area it covered)
        QVariantMap kept{{"drafts", QVariantMap{{"1", QVariantList{
            QVariantMap{{"uid", "k1"}, {"at", 1}, {"to", QVariant()}, {"shape", "arrow"}, {"box", QVariant()}, {"tail", QVariantList{0.42, 0.62}}, {"tip", QVariantList{0.59, 0.31}},
                        {"point", QVariant()}, {"text", "circle this whole row"}, {"thumb", ""}, {"mentions", QVariantList()}},
            QVariantMap{{"uid", "k2"}, {"at", 2}, {"to", QVariant()}, {"shape", "circle"}, {"box", QVariantList{0.3, 0.6, 0.4, 0.2}}, {"tail", QVariant()}, {"tip", QVariant()},
                        {"point", QVariant()}, {"text", "the caption says Mehdad"}, {"thumb", ""}, {"mentions", QVariantList()}}}}}}};
        // and a round sent before marks: its notes are read the same way
        kept["sent"] = QVariantMap{{"1", QVariantList{QVariantMap{{"at", 1765000000000.0}, {"to", "th_v"}, {"notes", QVariantList{
            QVariantMap{{"uid", "s1"}, {"at", 3}, {"to", QVariant()}, {"shape", "arrow"}, {"box", QVariant()}, {"tail", QVariantList{0.1, 0.9}}, {"tip", QVariantList{0.25, 0.75}},
                        {"point", QVariant()}, {"text", "this button"}, {"thumb", ""}},
            QVariantMap{{"uid", "s2"}, {"at", 4}, {"to", QVariant()}, {"shape", "box"}, {"box", QVariantList{0.1, 0.2, 0.3, 0.4}}, {"tail", QVariant()}, {"tip", QVariant()},
                        {"point", QVariant()}, {"text", "this panel"}, {"thumb", ""}},
            QVariantMap{{"uid", "s3"}, {"at", 5}, {"to", QVariant()}, {"mark", "area"}, {"area", QVariantList{0.5, 0.5, 0.2, 0.2}}, {"point", QVariant()}, {"text", "as it is"}, {"thumb", ""}}}}}}}};
        QCOMPARE(h.backend.setVideoNotes("ar_0123456789", kept), QString());
        QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nItem { VideoViewer { objectName: \"vv\" } }"), qPrintable(h.warnings.join("\n")));
        QObject *vv = h.find("vv");
        QVERIFY(vv);
        const QString man = R"({"sbvideo":1,"duration":20,"width":1920,"height":1080,"fps":30,)"
                            R"("file":{"sha":"1111111111111111111111111111111111111111111111111111111111111111","name":"t.mp4","mime":"video/mp4","size":1000},)"
                            R"("review":{"sha":"2222222222222222222222222222222222222222222222222222222222222222","size":900,"width":1280,"height":720},)"
                            R"("poster":{"sha":"3333333333333333333333333333333333333333333333333333333333333333","w":1280,"h":720,"at":1}})";
        const QVariantMap art{{"id", "ar_0123456789"}, {"version", 1}, {"latest", 1}, {"title", "Demo clip"}, {"kind", "video"}, {"content", man}};
        QMetaObject::invokeMethod(vv, "show", Q_ARG(QVariant, art));
        QTRY_VERIFY(vv->property("opened").toBool());
        h.eval(vv, "loadError = ''; previewUrl = 'file:///nothing.mp4'");
        // the kept notes, as marks
        QCOMPARE(h.eval(vv, "JSON.stringify(drafts.map(n => [n.mark, n.area, n.point, n.shape, n.tip]))").toString(),
                 QString(R"([["point",null,[0.59,0.31],null,null],["area",[0.3,0.6,0.4,0.2],null,null,null]])"));
        QCOMPARE(h.eval(vv, "JSON.stringify(sentGroups.map(g => g.notes.map(n => [n.mark, n.area, n.point, n.shape, n.tip])))").toString(),
                 QString(R"([[["point",null,[0.25,0.75],null,null],["area",[0.1,0.2,0.3,0.4],null,null,null],["area",[0.5,0.5,0.2,0.2],null,null,null]]])"));
        // a drag straight along, or in a corner, is still an area inside the frame
        QCOMPARE(h.eval(vv, "JSON.stringify([stage.areaOf([0.2, 0.5], [0.6, 0.5]), stage.areaOf([1, 1], [0.995, 0.4]), stage.areaOf([0.6, 0.7], [0.2, 0.1])])").toString(),
                 QString("[[0.2,0.5,0.4,0.01],[0.99,0.4,0.01,0.6],[0.2,0.1,0.4,0.6]]"));
        // the tools: Point and Area, Lucide icons; Area first chosen (a drag an area, a click a point)
        QObject *tools = h.find("videoTools");
        QVERIFY(tools);
        QCOMPARE(h.eval(tools, "JSON.stringify(options.map(o => [o.key, o.label, o.icon]))").toString(),
                 QString(R"([["point","Point","crosshair"],["area","Area","square-dashed"]])"));
        QCOMPARE(h.eval(vv, "tool").toString(), QString("area"));
        for (const char *icon : {"crosshair", "square-dashed"})
            QVERIFY2(QFile::exists(QString(":/icons/%1.svg").arg(icon)), icon);
        // the hint, always there while the note is empty
        QVERIFY(h.texts().contains("Marks show where; your note says what to do."));
        QVERIFY(!h.texts().contains(QRegularExpression("\\b(Box|Circle|Arrow)\\b")));
        // keys: P and A choose
        h.eval(vv, "keysHere()");
        QTest::keyClick(&h.view, Qt::Key_P);
        QCOMPARE(h.eval(vv, "tool").toString(), QString("point"));
        // Enter on the stage places the tool's mark in the middle; the arrows move it; a
        // screen reader is told so, and its press does the same
        auto *stage = qobject_cast<QQuickItem *>(h.find("videoStage"));
        QVERIFY(stage);
        QCOMPARE(h.eval(stage, "Accessible.name + ' | ' + Accessible.description").toString(),
                 QString("The video | Press Enter to put a point in the middle, then move it with the arrow keys."));
        stage->forceActiveFocus();
        QTRY_VERIFY(stage->hasActiveFocus());
        QTest::keyClick(&h.view, Qt::Key_Return);
        QCOMPARE(h.eval(vv, "JSON.stringify(draft)").toString(), QString(R"({"mark":"point","area":null,"point":[0.5,0.5]})"));
        QTest::qWait(50); // (the note field takes the keys once a mark is placed: back to the stage)
        stage->forceActiveFocus();
        QTRY_VERIFY(stage->hasActiveFocus());
        QTest::keyClick(&h.view, Qt::Key_Right);
        QCOMPARE(h.eval(vv, "JSON.stringify(draft.point)").toString(), QString("[0.51,0.5]"));
        QCOMPARE(h.eval(vv, "position").toString(), QString("at 0:00.0 · point"));
        h.eval(vv, "draft = null; keysHere()");
        QTest::keyClick(&h.view, Qt::Key_A);
        QCOMPARE(h.eval(vv, "tool").toString(), QString("area"));
        stage->forceActiveFocus();
        QTRY_VERIFY(stage->hasActiveFocus());
        QTest::keyClick(&h.view, Qt::Key_Return);
        QCOMPARE(h.eval(vv, "JSON.stringify(draft)").toString(), QString(R"({"mark":"area","area":[0.4,0.4,0.2,0.2],"point":null})"));
        // a note added with it keeps the mark, and the message says the place, not a shape
        auto *field = qobject_cast<QQuickItem *>(h.find("videoNoteField"));
        QVERIFY(field);
        field->setProperty("text", "Blur the sign");
        QVERIFY(h.eval(vv, "addNote()").toBool());
        QCOMPARE(h.eval(vv, "JSON.stringify([drafts[2].mark, drafts[2].area, drafts[2].point])").toString(), QString(R"(["area",[0.4,0.4,0.2,0.2],null])"));
        const QString text = h.backend.videoNotesText(QVariantMap{{"artifact", "ar_0123456789"}, {"version", 1}, {"title", "Demo clip"}, {"duration", 20}, {"fps", 30}},
                                                      h.eval(vv, "drafts").toList());
        QVERIFY2(text.contains("1. At 0:01.0, the user pointed at 59% from the left, 31% from the top:\n   circle this whole row\n"), qPrintable(text));
        QVERIFY2(text.contains("2. At 0:02.0, the user marked an area 30–70% from the left, 60–80% from the top:\n"), qPrintable(text));
        QVERIFY2(text.contains("3. At 0:00.0, the user marked an area 40–60% from the left, 40–60% from the top:\n   Blur the sign\n"), qPrintable(text));
        QVERIFY2(text.contains("\nMarks show where; each note's words say what to do."), qPrintable(text));
        // an edit that changes the mark's kind keeps the kind with its place (a click with
        // Area is a point), and a note without a mark can get one
        h.eval(vv, "startEdit(2); draft = { mark: 'point', area: null, point: [0.2, 0.3] }; saveEdit('Blur the sign')");
        QCOMPARE(h.eval(vv, "JSON.stringify([drafts[2].mark, drafts[2].area, drafts[2].point, editingUid, draft])").toString(), QString(R"(["point",null,[0.2,0.3],"",null])"));
        h.eval(vv, "drafts = drafts.concat([{ uid: 'k4', at: 6, to: null, mark: null, area: null, point: null, text: 'louder', thumb: '', mentions: [] }])");
        h.eval(vv, "startEdit(3); draft = { mark: 'area', area: [0.1, 0.1, 0.2, 0.2], point: null }; saveEdit('louder here')");
        QCOMPARE(h.eval(vv, "JSON.stringify([drafts[3].mark, drafts[3].area, drafts[3].point, drafts[3].text])").toString(), QString(R"(["area",[0.1,0.1,0.2,0.2],null,"louder here"])"));
        h.eval(vv, "startEdit(3); saveEdit('louder')"); // (nothing placed: the mark stays)
        QCOMPARE(h.eval(vv, "JSON.stringify([drafts[3].mark, drafts[3].area])").toString(), QString(R"(["area",[0.1,0.1,0.2,0.2]])"));
        // the picture: a point shown at the playhead, an area being placed, the empty field's hint
        // (SB_VIDEO_SAMPLE: a video to show under them; else the stage is black)
        if (const QString sample = qEnvironmentVariable("SB_VIDEO_SAMPLE"); !sample.isEmpty()) {
            h.eval(vv, "previewUrl = '" + QUrl::fromLocalFile(sample).toString() + "'");
            QTRY_VERIFY_WITH_TIMEOUT(h.eval(vv, "stage.ready").toBool(), 15000);
            h.eval(vv, "stage.seekTime(1.0)");
            QTRY_VERIFY_WITH_TIMEOUT(h.eval(vv, "Math.abs(stage.time - 1.0) < 0.1").toBool(), 15000);
        } else {
            h.eval(vv, "stage.shownTime = 1.0");
        }
        h.eval(vv, "loadError = ''; decodeError = false; draft = { mark: 'area', area: [0.25, 0.55, 0.5, 0.25], point: null }");
        QTRY_COMPARE(h.eval(vv, "shownShapes.length").toInt(), 1);
        QTRY_VERIFY(h.texts().contains("Marks show where; your note says what to do."));
        // (no QML warnings but the poster's, which has no server to come from here)
        const QStringList qmlWarnings = h.warnings.filter(QRegularExpression("^(?!.*QQuickImage)"));
        QVERIFY2(qmlWarnings.isEmpty(), qPrintable(qmlWarnings.join("\n")));
        h.shot("video-viewer-marks-" + look);
        QDir(Backend::videoNotesDir()).removeRecursively();
    }
}

// A send that ends after the viewer went on (closed, another version): the notes are sent all
// the same, so they leave that version's queue on disk (a second Send would post them twice).
// An Undo is for the version it was offered on. The marks shown are the same list while the
// same ones show (a playing video doesn't rebuild them each tick). Notes left on a version a
// newer one overtook can still be sent, and the viewer says what happens to them. A title's
// "%2" stays as typed in the message.
void SwitchboardTests::videoViewerSendAndVersions() {
    VideoHost host;
    QmlHarness h(1280, 820, host.url());
    h.backend.setEngine(h.view.engine());
    h.backend.m_baseChecked = true;
    QDir(Backend::videoNotesDir()).removeRecursively();
    h.backend.m_projectId = "pj";
    h.backend.m_threads.insert("th_v", QVariantMap{{"id", "th_v"}, {"project_id", "pj"}, {"kind", "chat"}, {"title", "Video chat"}});
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nItem { VideoViewer { objectName: \"vv\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *vv = h.find("vv");
    QVERIFY(vv);
    const QString man = R"({"sbvideo":1,"duration":20,"width":1920,"height":1080,"fps":30,)"
                        R"("file":{"sha":"1111111111111111111111111111111111111111111111111111111111111111","name":"t.mp4","mime":"video/mp4","size":1000},)"
                        R"("review":{"sha":"2222222222222222222222222222222222222222222222222222222222222222","size":900,"width":1280,"height":720},)"
                        R"("poster":{"sha":"3333333333333333333333333333333333333333333333333333333333333333","w":1280,"h":720,"at":1}})";
    auto art = [&](int version, int latest) {
        return QVariantMap{{"id", "ar_0123456789"}, {"version", version}, {"latest", latest}, {"title", "50%2 off %3 %4"}, {"kind", "video"},
                           {"thread_id", "th_v"}, {"project_id", "pj"}, {"content", man}};
    };
    const QString note = "({ uid: 'n' + i, at: i, to: null, mark: i === 1 ? 'area' : null, area: i === 1 ? [0.1, 0.1, 0.2, 0.2] : null, point: null, text: 'note ' + i, thumb: '', mentions: [] })";
    QMetaObject::invokeMethod(vv, "show", Q_ARG(QVariant, art(1, 1)));
    QTRY_VERIFY(vv->property("opened").toBool());
    h.eval(vv, "previewUrl = 'file:///nothing.mp4'; drafts = [1, 2].map(i => " + note + "); save()");
    QCOMPARE(h.backend.videoDraftCount("ar_0123456789"), 2);
    // the marks at the playhead: note 1's area at 1 s; a tick later it is the same list
    h.eval(vv, "stage.shownTime = 1.0");
    QCOMPARE(h.eval(vv, "shownShapes.length").toInt(), 1);
    QVERIFY(h.eval(vv, "(function() { const was = shownShapes; stage.shownTime = 1.1; return stage.time > 1.05 && was === shownShapes })()").toBool());
    h.eval(vv, "stage.shownTime = 5.0");
    QCOMPARE(h.eval(vv, "shownShapes.length").toInt(), 0);
    // an Undo doesn't cross to another version
    h.eval(vv, "removeNote(1)");
    QCOMPARE(h.eval(vv, "drafts.length").toInt(), 1);
    h.eval(vv, "latest = 2");
    QMetaObject::invokeMethod(vv, "take", Q_ARG(QVariant, art(2, 2)), Q_ARG(QVariant, -1));
    h.eval(vv, "undoRemove()");
    QCOMPARE(h.eval(vv, "ver").toInt(), 2);
    QCOMPARE(h.eval(vv, "drafts.length").toInt(), 0);
    // back on version 1, now an older one: its note can still be sent, and the viewer says so
    QMetaObject::invokeMethod(vv, "take", Q_ARG(QVariant, art(1, 2)), Q_ARG(QVariant, -1));
    h.eval(vv, "previewUrl = 'file:///nothing.mp4'");
    QVERIFY(!h.eval(vv, "newest").toBool());
    QCOMPARE(h.eval(vv, "drafts.length").toInt(), 1);
    QTRY_VERIFY(h.texts().contains("These notes are on version 1; the agent will match them to the newest."));
    QVERIFY(h.find("videoSend")->property("enabled").toBool());
    QVERIFY(h.texts().contains("Send 1 change")); // (one note; the plural form comes from the translation)
    // sent, and the viewer closed before the answer: the queue on disk is emptied all the same
    h.eval(vv, "send()");
    QVERIFY(vv->property("sending").toBool());
    QMetaObject::invokeMethod(vv, "close");
    QTRY_VERIFY(!host.message.isEmpty());
    QTRY_VERIFY(!vv->property("sending").toBool());
    QCOMPARE(h.backend.videoDraftCount("ar_0123456789"), 0);
    const QVariantList sent = h.backend.videoNotes("ar_0123456789").value("sent").toMap().value("1").toList();
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.first().toMap().value("notes").toList().size(), 1);
    // (the message: the title's "%2" as typed, version 1 in its text and its file's name)
    QVERIFY2(host.message["text"].toString().startsWith("Review of [50%2 off %3 %4](artifact:ar_0123456789) v1: 1 change\n\n1. At 0:01.0, the user marked an area 10–30% from the left, 10–30% from the top:\n   note 1\n"),
             qPrintable(host.message["text"].toString()));
    QCOMPARE(host.attachmentName, QString("review-01234567-v1.sbnotes.json"));
    // opened again: nothing waits to be sent twice
    QMetaObject::invokeMethod(vv, "show", Q_ARG(QVariant, art(1, 2)));
    QTRY_VERIFY(vv->property("opened").toBool());
    QCOMPARE(h.eval(vv, "drafts.length").toInt(), 0);
    QCOMPARE(h.eval(vv, "sentGroups.length").toInt(), 1);
    // "Sent to …" is the line of the version the notes were sent on: not another version's
    const auto saysSent = [&h] {
        return h.texts().contains("Sent to Video chat. The next version will show here.");
    };
    h.eval(vv, "sentTo = 'Video chat'; sentVer = 1");
    QTRY_VERIFY(saysSent());
    QMetaObject::invokeMethod(vv, "take", Q_ARG(QVariant, art(2, 2)), Q_ARG(QVariant, -1));
    QCOMPARE(h.eval(vv, "ver").toInt(), 2);
    QTRY_VERIFY(!saysSent());
    QMetaObject::invokeMethod(vv, "close");
    QTRY_VERIFY(!vv->property("visible").toBool());
    h.backend.removeVideoNotes("ar_0123456789");
    QStringList ours;
    for (const QString &w : h.warnings)
        if (!w.contains("QQuickImage") && !w.contains("QML Image"))
            ours << w;
    QVERIFY2(ours.isEmpty(), qPrintable(ours.join("\n")));
}

// The viewer sends to the video's chat: a question from that chat shows a banner (Answer opens
// the chat); "@" in the note field opens the models list inside the viewer, above the footer,
// and the chosen model goes with the note as a mention.
void SwitchboardTests::videoViewerAskedAndMentions() {
    QmlHarness h(1280, 820);
    QDir(Backend::videoNotesDir()).removeRecursively();
    h.backend.m_models = {QVariantMap{{"id", "pv/a"}, {"provider_id", "pv"}, {"name", "a"}, {"caps", QVariantMap{}}}};
    h.backend.m_providers = {QVariantMap{{"id", "pv"}, {"name", "Local"}, {"kind", "openai-compatible"}}};
    h.backend.m_modelsLoaded = true;
    h.backend.m_projectId = "pj";
    h.backend.m_threads.insert("th_v", QVariantMap{{"id", "th_v"}, {"project_id", "pj"}, {"kind", "chat"}, {"title", "Video chat"}, {"model_id", "pv/a"}});
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls\nItem { VideoViewer { objectName: \"vv\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *vv = h.find("vv");
    QVERIFY(vv);
    const QString man = R"({"sbvideo":1,"duration":20,"width":1920,"height":1080,"fps":30,)"
                        R"("file":{"sha":"1111111111111111111111111111111111111111111111111111111111111111","name":"t.mp4","mime":"video/mp4","size":1000},)"
                        R"("review":{"sha":"2222222222222222222222222222222222222222222222222222222222222222","size":900,"width":1280,"height":720},)"
                        R"("poster":{"sha":"3333333333333333333333333333333333333333333333333333333333333333","w":1280,"h":720,"at":1}})";
    const QVariantMap art{{"id", "ar_0123456789"}, {"version", 1}, {"latest", 1}, {"title", "Demo clip"}, {"kind", "video"},
                          {"thread_id", "th_v"}, {"project_id", "pj"}, {"content", man}};
    QMetaObject::invokeMethod(vv, "show", Q_ARG(QVariant, art));
    QTRY_VERIFY(vv->property("opened").toBool());
    QCOMPARE(h.eval(vv, "to.id").toString(), QString("th_v"));
    QVERIFY(h.texts().contains("Send changes to Video chat"));
    // the states the stage goes through before it plays (pictures with SB_SHOTS)
    h.eval(vv, "loadError = ''; previewUrl = ''; total = 21004211; received = 6300000");
    QTRY_VERIFY(h.texts().contains("Loading the preview"));
    h.shot("video-viewer-loading");
    h.eval(vv, "loadError = 'Connection refused'");
    QTRY_VERIFY(h.texts().contains("Try again"));
    h.shot("video-viewer-error");
    h.eval(vv, "loadError = ''; latest = 2; newVersion = 2");
    QTRY_VERIFY(h.texts().contains("Version 2 is ready"));
    h.shot("video-viewer-new-version");
    h.eval(vv, "latest = 1; newVersion = 0");
    auto *banner = qobject_cast<QQuickItem *>(h.find("videoQuestionBanner"));
    QVERIFY(banner);
    QVERIFY(!banner->isVisible());
    // a question from another chat: no banner; from this one: the banner
    h.backend.m_inbox = {QVariantMap{{"id", "ib0"}, {"kind", "question"}, {"project_id", "pj"}, {"thread_id", "th_other"}, {"body", "{}"}}};
    emit h.backend.inboxChanged();
    QCoreApplication::processEvents();
    QVERIFY(!banner->isVisible());
    h.backend.m_inbox << QVariantMap{{"id", "ib1"}, {"kind", "question"}, {"project_id", "pj"}, {"thread_id", "th_v"}, {"body", "{}"}};
    emit h.backend.inboxChanged();
    QTRY_VERIFY(banner->isVisible());
    QVERIFY(h.texts().contains("The agent has a question"));
    h.shot("video-viewer-question");
    // "@": the list, over the notes and above the note field
    auto *field = qobject_cast<QQuickItem *>(h.find("videoNoteField"));
    QVERIFY(field);
    h.eval(vv, "previewUrl = 'file:///nothing.mp4'"); // (the field is for a video that plays)
    field->forceActiveFocus();
    QTRY_VERIFY(field->hasActiveFocus());
    h.type("cut @");
    auto *panel = qobject_cast<QQuickItem *>(h.find("mentionPanel"));
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible() && panel->opacity() > 0.9);
    QTRY_COMPARE(h.eval(vv, "picker.rows.length").toInt(), 1);
    h.shot("video-viewer-mention-list");
    const QRectF p = panel->mapRectToScene(QRectF(0, 0, panel->width(), panel->height()));
    const QRectF f = field->mapRectToScene(QRectF(0, 0, field->width(), field->height()));
    QVERIFY2(p.bottom() <= f.top() && p.top() >= 0 && p.left() >= 0 && p.right() <= 1280,
             qPrintable(QString("list %1,%2 %3x%4, field top %5").arg(p.x()).arg(p.y()).arg(p.width()).arg(p.height()).arg(f.top())));
    QTest::keyClick(&h.view, Qt::Key_Return); // (the first model)
    QTRY_COMPARE(h.eval(vv, "tokens.mentions.length").toInt(), 1);
    QVERIFY(field->property("text").toString().startsWith("cut @"));
    QTRY_VERIFY(panel->opacity() < 0.05);
    h.backend.removeVideoNotes("ar_0123456789");
    QStringList ours;
    for (const QString &w : h.warnings)
        if (w.contains("Video") && !w.contains("QQuickImage") && !w.contains("QML Image"))
            ours << w;
    QVERIFY2(ours.isEmpty(), qPrintable(ours.join("\n")));
}
