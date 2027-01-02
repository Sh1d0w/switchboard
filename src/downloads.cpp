#include "downloads.h"
#include "backend.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QPointer>
#include <QRegularExpression>
#include <QSettings>
#include <QStorageInfo>
#include <QThreadPool>
#include <QUuid>
#include <algorithm>

static const QString savedKeys = QStringLiteral("downloads/saved"), askedKeys = QStringLiteral("downloads/asked"), copyKeys = QStringLiteral("downloads/copying");

static bool isSha(const QString &sha) {
    static const QRegularExpression hex("^[0-9a-f]{64}$");
    return hex.match(sha).hasMatch();
}

// a whole copy of it in the cache, under whatever name it was first asked for ("" none);
// toOpen: only under a name that is safe to open
static QString cachedAs(const QString &exact, const QString &sha, bool toOpen) {
    if (QFile::exists(exact))
        return exact;
    const QDir dir = QFileInfo(exact).dir();
    for (const QString &f : dir.entryList({sha + "-*"}, QDir::Files))
        if (!f.endsWith(QLatin1String(".part")) && !f.endsWith(QLatin1String(".sparse")) && (!toOpen || Downloads::opensHere(f)))
            return dir.filePath(f);
    return {};
}

static bool roomIn(const QString &dir, qint64 bytes) {
    const QStorageInfo disk(dir);
    return !disk.isValid() || disk.bytesAvailable() > bytes;
}

static qint64 keptOf(const QString &path) { return std::max(QFileInfo(path + ".part").size(), QFileInfo(path + ".sparse").size()); }

Downloads::Downloads(Backend *backend) : QObject(backend), m_backend(backend) {
    m_clock.start();
    now = [this] { return m_clock.elapsed(); };
    inFront = [] { return QGuiApplication::applicationState() == Qt::ApplicationActive; };
    m_timer.setInterval(TickMs);
    connect(&m_timer, &QTimer::timeout, this, &Downloads::tick);
    if (auto *app = qobject_cast<QGuiApplication *>(QCoreApplication::instance()))
        connect(app, &QGuiApplication::applicationStateChanged, this, [this] { if (inFront()) returned(); });
    // what is no longer there (a file the user moved, a part the cache let go) is forgotten
    QSettings s;
    s.beginGroup(savedKeys);
    for (const QString &sha : s.childKeys())
        if (!QFile::exists(s.value(sha).toString()))
            s.remove(sha);
    s.endGroup();
    s.beginGroup(askedKeys);
    for (const QString &k : s.childKeys())
        if (keptOf(Backend::blobPath(k.section('-', 1), s.value(k).toMap().value("name").toString())) == 0)
            s.remove(k);
    s.endGroup();
    s.beginGroup(copyKeys); // (the app ended in the middle of a copy)
    for (const QString &k : s.childKeys()) {
        const QFileInfo part(s.value(k).toString());
        if (part.exists() && part.lastModified().secsTo(QDateTime::currentDateTime()) < 60)
            continue; // (another window of the app may be writing it)
        QFile::remove(part.filePath());
        s.remove(k);
    }
}

// Only inert kinds open directly: the name may come from an agent, and the desktop picks the app
// by it (an .html would open in the browser, outside every guard; a .desktop or .jar could run).
bool Downloads::opensHere(const QString &name) {
    static const QStringList inert{"png", "jpg", "jpeg", "gif", "webp", "bmp", "pdf", "txt", "md", "csv", "log", "json"};
    return inert.contains(QFileInfo(name).suffix().toLower());
}

// What is known of it: from this run, or what an earlier one saved or left partly here.
Downloads::Item *Downloads::known(const QString &kind, const QString &sha, const QString &name) {
    const QString key = kind + ":" + sha;
    if (auto it = m_items.find(key); it != m_items.end()) {
        if (it->phase != "done" || it->saved.isEmpty() || QFile::exists(it->saved))
            return &*it;
        m_items.erase(it); // (deleted or moved since: as never asked for)
        if (QSettings s; !QFile::exists(s.value(savedKeys + "/" + sha).toString()))
            s.remove(savedKeys + "/" + sha);
    }
    Item item{kind, sha, name};
    QSettings s;
    if (const QString saved = s.value(savedKeys + "/" + sha).toString(); kind != "Pages" && !saved.isEmpty() && QFile::exists(saved)) {
        item.phase = "done";
        item.saved = saved;
        item.total = item.received = QFileInfo(saved).size();
    } else if (const QVariantMap asked = s.value(askedKeys + "/" + kind + "-" + sha).toMap(); !asked.isEmpty()) {
        item.name = asked.value("name").toString(); // (its part is under that name)
        item.received = keptOf(Backend::blobPath(sha, item.name));
        if (item.received <= 0)
            return nullptr;
        item.phase = "stopped";
        item.opened = true;
        item.total = asked.value("total").toLongLong();
    } else {
        return nullptr;
    }
    return &*m_items.insert(key, item);
}

QVariantMap Downloads::state(const QString &kind, const QString &sha, const QString &name) {
    if (!isSha(sha))
        return {{"phase", QString()}};
    const Item *known = this->known(kind, sha, name);
    Item d = known ? *known : Item{kind, sha, name};
    if (kind == "File" && d.phase == "done" && d.saved.isEmpty() && !opensHere(name))
        d = Item{kind, sha, name}; // (fetched to open under another name: this one is still to be saved)
    const bool here = !d.active() && !cachedAs(Backend::blobPath(sha, name), sha, opensHere(name)).isEmpty();
    return {{"phase", d.phase}, {"received", double(d.received)}, {"total", double(d.total)}, {"started", d.started}, {"opened", d.opened},
            {"saving", d.saving}, {"perSecond", double(d.perSecond)}, {"left", d.left}, {"why", d.why}, {"resumable", d.resumable},
            {"recent", d.recent}, {"saved", d.saved}, {"url", d.path.isEmpty() ? QString() : QUrl::fromLocalFile(d.path).toString()}, {"here", here}, {"opensHere", d.saved.isEmpty() && opensHere(name)}};
}

void Downloads::start(const QString &kind, const QVariantMap &file) {
    const QString sha = file.value("sha").toString(), name = file.value("name").toString(), key = kind + ":" + sha;
    if (!isSha(sha) || m_runs.contains(key))
        return;
    const Item *was = known(kind, sha, name);
    if (was && was->phase == "done" && !was->saved.isEmpty()) {
        if (kind == "Save")
            emit told((was->target.isEmpty() ? tr("%1 is in Downloads already") : tr("%1 is saved already")).arg(QFileInfo(was->saved).fileName()), tr("Show in folder"), key);
        else
            m_backend->showInFolder(was->saved);
        return;
    }
    if (kind == "File" && opensHere(name)) {
        if (const QString path = cachedAs(Backend::blobPath(sha, name), sha, true); !path.isEmpty()) {
            QDesktopServices::openUrl(QUrl::fromLocalFile(path));
            return;
        }
    }
    Item item{kind, sha, name, file.value("mime").toString()};
    item.total = file.value("size").toLongLong();
    begin(item);
}

void Downloads::saveAs(const QVariantMap &file, const QString &target) {
    Item item{QStringLiteral("Save"), file.value("sha").toString(), file.value("name").toString(), file.value("mime").toString()};
    item.total = file.value("size").toLongLong();
    item.target = target.startsWith(QLatin1String("file:"), Qt::CaseInsensitive) ? QUrl(target).toLocalFile() : target;
    if (isSha(item.sha) && !item.target.isEmpty() && !m_runs.contains(item.key()))
        begin(item);
}

void Downloads::begin(Item item) {
    const QString key = item.key();
    if (const Item *was = known(item.kind, item.sha, item.name); was && was->phase != "done") {
        // (another row names it otherwise: what came goes on under this name, which says what becomes of it)
        const QString old = Backend::blobPath(item.sha, was->name), path = Backend::blobPath(item.sha, item.name);
        if (old != path && !m_backend->m_blobJobs.contains(old) && !m_backend->m_blobJobs.contains(path) && keptOf(path) == 0)
            QFile::rename(old + ".part", path + ".part");
        item.received = was->received;
        item.opened = was->opened;
        if (item.total <= 0)
            item.total = was->total;
    }
    if (item.total <= 0)
        item.total = -1;
    item.phase = "running";
    Run run;
    const int handle = run.handle = m_backend->newBlobHandle();
    run.at = run.byteAt = run.saidAt = now();
    m_runs.insert(key, run);
    if (item.target.isEmpty()) // (one to a place picked in a dialog is asked for there again)
        QSettings().setValue(askedKeys + "/" + item.kind + "-" + item.sha, QVariantMap{{"total", item.total}, {"name", item.name}});
    set(item);
    if (ticks && !m_timer.isActive())
        m_timer.start();
    const QString exact = Backend::blobPath(item.sha, item.name);
    if (const QString other = cachedAs(exact, item.sha, item.kind == "File" && opensHere(item.name)); !other.isEmpty() && other != exact)
        return arrived(key, handle, other);
    m_backend->cacheBlob(
        item.sha, item.name, [this, key, handle](const QString &path) { arrived(key, handle, path); },
        [this, key, handle, exact](const QString &why) {
            if (m_runs.value(key).handle != handle)
                return;
            const auto [say, again] = words(why);
            failed(key, say, again, again ? keptOf(exact) : 0);
        },
        [this, key, handle](qint64 received, qint64 total) {
            if (auto run = m_runs.find(key); run != m_runs.end() && run->handle == handle) {
                run->got = received;
                run->total = total;
            }
        },
        handle, nullptr, true);
}

// Copies from to dir/name (a new name when one is there), or over target. On a thread of the pool.
static QString copyOut(const QString &from, const QString &part, const QString &target, bool over, const std::function<QString()> &newName, QString *why) {
    QFile in(from), out(part);
    if (!in.open(QIODevice::ReadOnly)) {
        *why = in.errorString();
        return {};
    }
    if (!out.open(QIODevice::WriteOnly | QIODevice::NewOnly)) {
        *why = out.errorString();
        return {};
    }
    while (!in.atEnd()) {
        const QByteArray piece = in.read(1024 * 1024);
        if (piece.isEmpty() || out.write(piece) != piece.size()) {
            *why = piece.isEmpty() ? in.errorString() : out.errorString();
            out.remove();
            return {};
        }
    }
    if (!out.flush()) {
        *why = out.errorString();
        out.remove();
        return {};
    }
    out.close();
    QString to = target;
    if (over)
        QFile::remove(to);
    for (int n = 0; n < (over ? 1 : 10); ++n, to = newName()) // (rename never replaces: another file took the name meanwhile)
        if (QFile::rename(out.fileName(), to))
            return to;
    *why = out.errorString();
    out.remove();
    return {};
}

void Downloads::arrived(const QString &key, int handle, const QString &path) {
    auto run = m_runs.find(key);
    if (run == m_runs.end() || run->handle != handle)
        return;
    Item item = m_items.value(key);
    item.path = path;
    item.received = item.total = QFileInfo(path).size();
    item.started = true;
    item.phase = "running";
    item.perSecond = 0;
    item.left = -1;
    item.saving = item.kind == "Save" || (item.kind == "File" && !opensHere(item.name));
    set(item);
    if (!item.saving)
        return done(key);
    const bool over = !item.target.isEmpty();
    const QString name = Backend::isPicture(item.mime) ? Backend::pictureFileName(item.name, item.mime) : Backend::attachmentFileName(item.name);
    auto local = [](const QString &url) { return url.startsWith(QLatin1String("file:")) ? QUrl(url).toLocalFile() : url; };
    const QString target = over ? item.target : local(m_backend->downloadPath(name));
    // (a name of its own: NAME.part may be a browser's)
    const QString id = QUuid::createUuid().toString(QUuid::Id128).left(8), part = target + "." + id + ".part";
    QSettings().setValue(copyKeys + "/" + id, part);
    const QPointer<Downloads> alive(this);
    QThreadPool::globalInstance()->start([alive, key, handle, path, target, over, name, id, part] {
        const QFileInfo t(target), plain(name);
        int n = 1;
        QString why;
        const QString base = plain.completeBaseName(), ext = plain.suffix().isEmpty() ? QString() : "." + plain.suffix();
        auto newName = [&] {
            QString to;
            do
                to = t.dir().filePath(QStringLiteral("%1 (%2)%3").arg(base).arg(++n).arg(ext));
            while (QFile::exists(to));
            return to;
        };
        const QString saved = copyOut(path, part, target, over, newName, &why);
        QSettings().remove(copyKeys + "/" + id);
        const bool room = !saved.isEmpty() || roomIn(t.path(), QFileInfo(path).size());
        QMetaObject::invokeMethod(qApp, [alive, key, handle, saved, room, why] {
            if (alive)
                alive->copied(key, handle, saved, room, why);
        }, Qt::QueuedConnection);
    });
}

void Downloads::copied(const QString &key, int handle, const QString &saved, bool room, const QString &why) {
    auto run = m_runs.find(key);
    if (run == m_runs.end() || run->handle != handle)
        return;
    if (saved.isEmpty())
        return failed(key, room ? tr("Couldn't save it: %1").arg(why) : tr("Not enough space on this computer"), true, m_items.value(key).received);
    Item item = m_items.value(key);
    item.saved = saved;
    m_items.insert(key, item);
    done(key);
}

void Downloads::done(const QString &key) {
    const Run run = m_runs.take(key);
    Item item = m_items.value(key);
    item.phase = "done";
    item.saving = false;
    item.recent = true;
    QSettings s;
    s.remove(askedKeys + "/" + item.kind + "-" + item.sha);
    if (!item.saved.isEmpty() && item.target.isEmpty()) {
        s.setValue(savedKeys + "/" + item.sha, item.saved);
        // (the same file under its other button)
        Item twin = item;
        twin.kind = item.kind == "Save" ? "File" : "Save";
        twin.recent = twin.opened = false;
        if (!m_runs.contains(twin.key()))
            set(twin);
    }
    const bool quick = now() - run.at < QuickMs;
    set(item);
    if (item.kind == "Save" || !seen(key)) {
        // (small pages of a viewer that closed: no news)
        if (item.kind != "Pages" || item.total > 20 * 1024 * 1024)
            tell(item);
    } else if (item.kind == "File" && item.saved.isEmpty()) {
        if (quick && inFront())
            QDesktopServices::openUrl(QUrl::fromLocalFile(item.path));
        else if (!item.opened)
            tell(item);
    } else if (!item.saved.isEmpty() && !item.opened) {
        tell(item);
    }
}

void Downloads::failed(const QString &key, const QString &why, bool resumable, qint64 kept) {
    m_runs.remove(key);
    Item item = m_items.value(key);
    item.phase = "failed";
    item.saving = false;
    item.opened = true;
    item.why = why;
    item.resumable = resumable;
    item.perSecond = 0;
    item.left = -1;
    item.received = !resumable ? 0 : kept;
    if (!resumable)
        QSettings().remove(askedKeys + "/" + item.kind + "-" + item.sha);
    set(item);
    if (item.kind == "Save" || !seen(key))
        tell(item);
}

void Downloads::tell(const Item &item) {
    if (!inFront()) {
        m_unseen.append(item.key());
        return;
    }
    const QString name = item.saved.isEmpty() ? item.name : QFileInfo(item.saved).fileName();
    if (item.phase == "failed")
        emit told(tr("Couldn't download %1: %2").arg(name, item.why), !item.resumable ? QString() : item.received > 0 ? tr("Resume") : tr("Try again"), item.key());
    else if (!item.saved.isEmpty())
        emit told((item.target.isEmpty() ? tr("Saved %1 to Downloads") : tr("Saved %1")).arg(name), tr("Show in folder"), item.key());
    else
        emit told(tr("Downloaded %1").arg(name), item.kind == "Pages" ? QString() : tr("Open"), item.key());
}

void Downloads::returned() {
    for (const QString &key : m_items.keys()) // (saved files may have been deleted meanwhile)
        if (const QString saved = m_items.value(key).saved; !saved.isEmpty() && !QFile::exists(saved))
            emit changed(key);
    const QStringList keys = std::exchange(m_unseen, {});
    QList<Item> ended;
    for (const QString &key : keys)
        if (const Item item = m_items.value(key); item.phase == "failed" || item.phase == "done")
            ended.append(item);
    if (ended.size() > 1 && std::all_of(ended.cbegin(), ended.cend(), [](const Item &i) { return i.phase == "done" && !i.saved.isEmpty(); })) {
        emit told(tr("Downloaded %n files", "", int(ended.size())), tr("Show in folder"), ended.last().key());
        return;
    }
    // (each replaces the one before: a failure stays)
    std::stable_partition(ended.begin(), ended.end(), [](const Item &i) { return i.phase == "done"; });
    for (const Item &item : std::as_const(ended))
        tell(item);
}

void Downloads::stop(const QString &key) {
    const auto run = m_runs.constFind(key);
    Item item = m_items.value(key);
    // (the second click of a double click lands on the Stop that just came up; a copy is seconds at most)
    if (run == m_runs.constEnd() || item.saving || now() - run->at < DoubleClickMs)
        return;
    const Run r = m_runs.take(key);
    m_backend->cancelBlobFetch(r.handle);
    item.received = std::max(r.got, keptOf(Backend::blobPath(item.sha, item.name)));
    if (item.received > 0) {
        item.phase = "stopped";
        item.opened = true;
        item.perSecond = 0;
        item.left = -1;
        set(item);
        return;
    }
    QSettings().remove(askedKeys + "/" + item.kind + "-" + item.sha);
    m_items.remove(key);
    emit changed(key);
}

void Downloads::act(const QString &key) {
    const Item item = m_items.value(key);
    if (item.phase == "stopped" || item.phase == "failed") {
        if (!m_runs.contains(key))
            begin([&] { Item again{item.kind, item.sha, item.name, item.mime}; again.total = item.total; again.target = item.target; return again; }());
    } else if (!item.saved.isEmpty()) {
        m_backend->showInFolder(item.saved);
    } else if (item.phase == "done" && opensHere(item.name) && QFile::exists(item.path)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(item.path));
    }
}

void Downloads::shows(const QString &key, bool on) {
    const int n = m_shown.value(key) + (on ? 1 : -1);
    if (n > 0) {
        m_shown.insert(key, n);
        return;
    }
    m_shown.remove(key);
    // (its buttons stay until the user has looked elsewhere)
    if (auto it = m_items.find(key); it != m_items.end() && it->recent) {
        it->recent = false;
        emit changed(key);
    }
}

void Downloads::tick() {
    const qint64 t = now();
    for (const QString &key : m_runs.keys()) {
        const auto it = m_runs.find(key);
        if (it == m_runs.end()) // (ended by who heard of another)
            continue;
        Run &run = *it;
        Item item = m_items.value(key);
        if (item.saving) {
            if (!item.opened && t - run.at >= OpenMs) {
                item.opened = true;
                set(item);
            }
            continue;
        }
        if (run.got != run.bytes) {
            if (run.got < run.bytes) // (it starts over)
                run.samples.clear();
            run.bytes = run.got;
            run.byteAt = t;
        }
        const bool waiting = t - run.byteAt >= StallMs;
        if (waiting) {
            run.samples.clear();
            run.measured = -1;
        } else if (run.bytes >= 0) {
            if (run.measured < 0)
                run.measured = t;
            run.samples.append({t, run.bytes});
            while (run.samples.size() > 2 && run.samples.first().first < t - 10000)
                run.samples.removeFirst();
        }
        const bool was = item.phase == "waiting";
        item.phase = waiting ? "waiting" : "running";
        if (run.bytes >= 0)
            item.received = run.bytes;
        if (run.total > 0)
            item.total = run.total;
        item.started = item.started || run.bytes >= 0;
        item.opened = item.opened || t - run.at >= OpenMs;
        if (waiting || was || t - run.saidAt >= SayMs) { // (words once a second, or they flicker)
            run.saidAt = t;
            const auto first = run.samples.value(0), last = run.samples.isEmpty() ? first : run.samples.last();
            item.perSecond = last.first > first.first ? (last.second - first.second) * 1000 / (last.first - first.first) : 0;
            item.left = item.perSecond > 0 && item.total > 0 && t - run.measured >= 5000 ? double(item.total - item.received) / double(item.perSecond) : -1;
        }
        set(item);
    }
    if (m_runs.isEmpty())
        m_timer.stop();
}

void Downloads::set(const Item &item) {
    m_items.insert(item.key(), item);
    emit changed(item.key());
}

// Why it failed in the user's words, and whether trying again can help.
QPair<QString, bool> Downloads::words(const QString &why) const {
    const int status = m_backend->m_blobStatus;
    if (status == Backend::BlobNotWritten) {
        const bool room = roomIn(QFileInfo(Backend::blobPath(QString(64, '0'), {})).path(), 16 * 1024 * 1024);
        return {room ? tr("Couldn't keep the file on this computer") : tr("Not enough space on this computer"), true};
    }
    if (status == 404)
        return {tr("No longer on the server"), false};
    if (status == 401 || status == 403)
        return {tr("The server refused it (HTTP %1)").arg(status), true};
    if (status >= 500)
        return {tr("The server had a problem (HTTP %1)").arg(status), true};
    if (status > 0)
        return {tr("The server answered HTTP %1").arg(status), true};
    if (why == Backend::timedOut())
        return {tr("The connection is too slow or was lost"), true};
    return {why == Backend::refusedText() ? why : tr("No connection"), true};
}
