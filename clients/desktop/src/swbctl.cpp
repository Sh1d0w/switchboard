#include "swbctl.h"

#include "semver.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>
#include <QTemporaryFile>
#include <QTimer>
#include <algorithm>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static bool syncFile(QFile &f);
static void syncDir(const QString &dir);

static const qint64 kMaxBinary = 512LL << 20; // (a swbctl is ~40 MB)
static const qint64 kMaxSmall = 4 << 20;      // a manifest, a signature, the API's release
static const int kStallMs = 60000;            // a download that sends nothing this long is given up
static const int kBinaryMs = 30 * 60000;      // the binary, all of it
static const int kSmallMs = 60000;            // a small file
static const int kOptionalMs = 10000;         // a signature fetched for a copy already here

Swbctl::Swbctl(QObject *parent)
    : QObject(parent), m_stallMs(kStallMs), m_binaryMs(kBinaryMs), m_smallMs(kSmallMs), m_optionalMs(kOptionalMs) {
    m_lock = compiledLock();
    m_source = defaultSource(&m_sourceError);
    m_dir = managedDir();
    m_arch = ownArch();
    m_override = qEnvironmentVariable("SB_SWBCTL");
    m_lockPath = qEnvironmentVariable("SB_SWBCTL_LOCK");
    const QString app = QCoreApplication::applicationDirPath();
    for (const QString &s : {QDir::cleanPath(app + "/../lib/switchboard/swbctl"), QStringLiteral("/usr/lib/switchboard/swbctl")})
        if (!m_seeds.contains(s))
            m_seeds << s;
}

Swbctl::~Swbctl() {
    ++m_gen;
    if (m_reply)
        m_reply->abort();
    discardPart();
    delete m_hash;
}

Swbctl *Swbctl::shared() {
    static QPointer<Swbctl> one;
    if (!one)
        one = new Swbctl(QCoreApplication::instance());
    return one;
}

Swbctl::Lock Swbctl::parseLock(const QByteArray &json) {
    Lock l;
    QJsonParseError pe;
    const QJsonObject o = QJsonDocument::fromJson(json, &pe).object();
    if (pe.error != QJsonParseError::NoError || o.isEmpty()) {
        l.problem = tr("This app's swbctl.lock isn't readable, so it can't check Switchboard's tools.");
        return l;
    }
    l.version = o.value("version").toString();
    l.repo = o.value("repo").toString();
    const QJsonObject assets = o.value("assets").toObject();
    for (auto it = assets.begin(); it != assets.end(); ++it) {
        const QJsonObject a = it.value().toObject();
        const QByteArray sum = a.value("sha256").toString().toLatin1();
        const qint64 size = a.value("size").toInteger(-1);
        static const QRegularExpression hex("^[0-9a-f]{64}$");
        if (!hex.match(QString::fromLatin1(sum)).hasMatch() || size <= 0) {
            l.problem = tr("This app's swbctl.lock has a bad entry for %1.").arg(it.key());
            return l;
        }
        l.assets.insert(it.key(), Asset{sum, size});
    }
    static const QRegularExpression repoRe("^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$");
    if (!SemVer::isRelease(l.version) || !repoRe.match(l.repo).hasMatch())
        l.problem = tr("This app's swbctl.lock names no release of Switchboard's tools.");
    else if (l.assets.isEmpty())
        l.problem = tr("This build of the app pins swbctl %1 but holds none of its hashes yet (bin/bump-swbctl writes them), so it can't check Switchboard's tools. For development, point SB_SWBCTL at a swbctl.").arg(l.version);
    return l;
}

Swbctl::Lock Swbctl::compiledLock() {
    const QString path = qEnvironmentVariableIsSet("SB_SWBCTL_LOCK") ? qEnvironmentVariable("SB_SWBCTL_LOCK") : QStringLiteral(":/swbctl.lock");
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        Lock l;
        l.problem = tr("This app's swbctl.lock is missing (%1).").arg(path);
        return l;
    }
    return parseLock(f.read(1 << 20));
}

QString Swbctl::ownArch() {
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == "x86_64")
        return "amd64";
    if (cpu == "arm64")
        return "arm64";
    return {};
}

QString Swbctl::managedDir() {
    // named in full: the app's organisation and name are both "switchboard", so its own data
    // directory would be inside the server's (~/.local/share/switchboard), which backups own
    QString data = qEnvironmentVariable("XDG_DATA_HOME");
    if (!QDir::isAbsolutePath(data))
        data = QDir::homePath() + "/.local/share";
    return data + "/switchboard-desktop/bin";
}

Swbctl::Source Swbctl::defaultSource(QString *err) {
    Source s{"https://github.com", "https://api.github.com", false, {}};
    const QString test = qEnvironmentVariable("SB_RELEASE_TEST_URL");
    if (!test.isEmpty()) {
        const QUrl u(test);
        const QString host = u.host();
        const bool loopback = host == "localhost" || QHostAddress(host).isLoopback();
        if (!u.isValid() || (u.scheme() != "http" && u.scheme() != "https") || host.isEmpty() || !loopback) {
            if (err)
                *err = tr("SB_RELEASE_TEST_URL=%1 isn't an http(s) URL on this computer (127.0.0.1, ::1 or localhost): it is for tests only.").arg(test);
            return s;
        }
        QString base = test;
        while (base.endsWith('/'))
            base.chop(1);
        s = Source{base, base + "/api", true, [](std::function<void(const QString &)> done) { done({}); }}; // never a token to a test source
        return s;
    }
    s.token = [](std::function<void(const QString &)> done) { userToken(QCoreApplication::instance(), done); };
    return s;
}

void Swbctl::userToken(QObject *context, std::function<void(const QString &)> done) {
    for (const char *k : {"SB_GITHUB_TOKEN", "GH_TOKEN"})
        if (const QString v = qEnvironmentVariable(k).trimmed(); !v.isEmpty())
            return done(v);
    if (QStandardPaths::findExecutable("gh").isEmpty())
        return done({});
    auto *p = new QProcess(context);
    auto fired = std::make_shared<bool>(false);
    auto answer = [p, done, fired](const QString &token) {
        if (*fired)
            return;
        *fired = true;
        p->deleteLater();
        done(token);
    };
    QObject::connect(p, &QProcess::finished, p, [p, answer](int code, QProcess::ExitStatus st) {
        answer(st == QProcess::NormalExit && code == 0 ? QString::fromUtf8(p->readAllStandardOutput()).trimmed() : QString());
    });
    QObject::connect(p, &QProcess::errorOccurred, p, [answer](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            answer({});
    });
    QTimer::singleShot(10000, p, [p] { p->kill(); });
    p->start("gh", {"auth", "token", "--hostname", "github.com"});
}

bool Swbctl::canChoose() const { return m_state == "failed" && m_override.isEmpty() && m_lock.problem.isEmpty() && asset() != nullptr; }

void Swbctl::setLock(const Lock &lock) { m_lock = lock; m_goodStat.clear(); }
void Swbctl::setDir(const QString &dir) { m_dir = dir; m_goodStat.clear(); }
void Swbctl::setSource(const Source &source) { m_source = source; m_sourceError.clear(); emit changed(); }
void Swbctl::setSeeds(const QStringList &seeds) { m_seeds = seeds; }
void Swbctl::setOverride(const QString &path) { m_override = path; m_program.clear(); emit changed(); }
void Swbctl::setLockPath(const QString &path) { m_lockPath = path; emit changed(); }
void Swbctl::setTimeouts(int stallMs, int binaryMs, int smallMs, int optionalMs) {
    m_stallMs = stallMs;
    m_binaryMs = binaryMs;
    m_smallMs = smallMs;
    m_optionalMs = optionalMs;
}

QString Swbctl::devNotice() const {
    QStringList lines;
    if (!m_override.isEmpty())
        lines << tr("SB_SWBCTL=%1: this app runs that swbctl as it is, without checking it is the release it pins.").arg(m_override);
    if (!m_lockPath.isEmpty())
        lines << tr("SB_SWBCTL_LOCK=%1: the release this app pins, and its hashes, come from that file, not from the app.").arg(m_lockPath);
    if (m_source.test)
        lines << tr("SB_RELEASE_TEST_URL=%1: Switchboard's tools are downloaded from there, not from GitHub.").arg(m_source.web);
    return lines.join('\n');
}

// ---------- the release's signature ----------

static const char *kManifest = "manifest.json";
static const char *kManifestSig = "manifest.json.sig";
static const int kMaxManifest = 512 * 1024;

QString Swbctl::checkManifest(const QByteArray &manifest, const QByteArray &sigLine, const Lock &lock, const QString &asset) {
    if (manifest.size() > kMaxManifest)
        return tr("the release's manifest.json is too long.");
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(manifest, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return tr("the release's manifest.json isn't a release manifest.");
    const QJsonObject o = doc.object();
    if (o.value("version").toString() != lock.version)
        return tr("the release's manifest is for version %1, not %2.").arg(o.value("version").toString(), lock.version);
    const QJsonObject a = o.value("assets").toObject().value(asset).toObject();
    const auto pinned = lock.assets.constFind(asset);
    if (pinned == lock.assets.constEnd() || a.value("sha256").toString().toLatin1() != pinned->sha256 || !a.value("size").isDouble() ||
        qint64(a.value("size").toDouble()) != pinned->size)
        return tr("the release's manifest doesn't name the file this app pins for %1 (its SHA-256 or size differs).").arg(asset);
    const QByteArray line = sigLine.trimmed();
    const auto sig = QByteArray::fromBase64Encoding(line, QByteArray::AbortOnBase64DecodingErrors);
    if (line.isEmpty() || line.contains('\n') || !sig || sig.decoded.size() != 64)
        return tr("the release's manifest.json.sig isn't a signature (one line of base64, 64 bytes).");
    return {};
}

QByteArray Swbctl::updateSig(const QByteArray &manifest, const QByteArray &sigLine) {
    const QJsonObject o{{"manifest", QString::fromLatin1(manifest.toBase64())}, {"signature", QString::fromLatin1(sigLine.trimmed())}};
    return QJsonDocument(o).toJson(QJsonDocument::Compact) + '\n';
}

bool Swbctl::parseUpdateSig(const QByteArray &sig, QByteArray *manifest, QByteArray *sigLine) {
    if (sig.size() > (1 << 20))
        return false;
    const QJsonObject o = QJsonDocument::fromJson(sig).object();
    const auto m = QByteArray::fromBase64Encoding(o.value("manifest").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    const QString line = o.value("signature").toString();
    if (!m || m.decoded.isEmpty() || line.isEmpty())
        return false;
    *manifest = m.decoded;
    *sigLine = line.toLatin1();
    return true;
}

QString Swbctl::writeSig(const QByteArray &content) {
    QFile *f = newPart("swbctl-" + m_lock.version + ".sig");
    if (!f)
        return tr("Can't write in %1.").arg(m_dir);
    const QString part = f->fileName();
    const bool ok = f->write(content) == content.size() && syncFile(*f);
    f->close();
    delete f;
    if (!ok || ::rename(QFile::encodeName(part).constData(), QFile::encodeName(target() + ".sig").constData()) != 0) {
        QFile::remove(part);
        return tr("Can't put %1 in place.").arg(target() + ".sig");
    }
    syncDir(m_dir);
    return {};
}

void Swbctl::checkPlacedSig() {
    QFile f(target() + ".sig");
    if (!f.exists())
        return;
    QByteArray manifest, line;
    if (!f.open(QIODevice::ReadOnly) || !parseUpdateSig(f.read((1 << 20) + 1), &manifest, &line) || !checkManifest(manifest, line, m_lock, assetName()).isEmpty()) {
        f.close();
        QFile::remove(target() + ".sig");
    }
}

const Swbctl::Asset *Swbctl::asset() const {
    auto it = m_lock.assets.constFind(assetName());
    return it == m_lock.assets.constEnd() || m_arch.isEmpty() ? nullptr : &it.value();
}

QString Swbctl::target() const { return m_dir + "/swbctl-" + m_lock.version; }

void Swbctl::setState(const QString &state) {
    m_state = state;
    emit changed();
}

void Swbctl::ensure(std::function<void(const QString &)> done) {
    m_waiting << done;
    if (m_busy)
        return;
    m_busy = true;
    // checked already in this run, and still the same file: no need to run it again
    if (m_state == "ready" && !m_program.isEmpty() && (m_program == m_override || (m_program == target() && matches(m_program)))) {
        const int gen = ++m_gen;
        QTimer::singleShot(0, this, [this, gen] {
            if (gen == m_gen)
                finish({});
        });
        return;
    }
    start();
}

void Swbctl::retry() {
    if (!m_busy)
        ensure([](const QString &) {});
}

void Swbctl::cancel() {
    if (!m_busy)
        return;
    ++m_gen; // (whatever is under way answers nobody now)
    if (m_reply)
        m_reply->abort();
    discardPart();
    finish(tr("Stopped: Switchboard's tools weren't fetched."));
}

void Swbctl::finish(const QString &err) {
    m_busy = false;
    m_error = err;
    m_state = err.isEmpty() ? "ready" : "failed";
    if (!err.isEmpty())
        m_program.clear();
    m_apiToken.fill(QChar(u'\0')); // (the token is asked again next time; see source.go)
    m_apiToken.clear();
    m_apiAssets.clear();
    emit changed();
    const auto waiting = m_waiting;
    m_waiting.clear();
    for (const auto &w : waiting)
        w(err);
}

void Swbctl::start() {
    ++m_gen;
    m_error.clear();
    m_sigFresh = false;
    if (!m_override.isEmpty())
        return useOverride();
    if (!m_lock.problem.isEmpty())
        return finish(m_lock.problem);
    if (m_arch.isEmpty())
        return finish(tr("Switchboard's tools exist for x86_64 and arm64 computers only, not this one (%1).").arg(QSysInfo::currentCpuArchitecture()));
    if (!asset())
        return finish(tr("This app pins no swbctl for this computer's CPU (%1).").arg(m_arch));
    setState("checking");
    if (const QString err = prepareDir(); !err.isEmpty())
        return finish(err);
    removeStaleParts();
    const QString t = target();
    if (QFileInfo::exists(t)) {
        if (matches(t)) {
            m_program = t;
            checkPlacedSig();
            return sigThenVerify(); // (a lost signature is fetched again)
        }
        // a stale or changed copy: never run, downloaded again
        QFile::remove(t);
        QFile::remove(t + ".sig");
        m_goodStat.clear();
    }
    for (const QString &seed : m_seeds)
        if (QFileInfo(seed).isFile() && matches(seed)) {
            if (const QString err = installCopy(seed); !err.isEmpty())
                return finish(err);
            return sigThenVerify();
        }
    download();
}

void Swbctl::useOverride() {
    const QFileInfo fi(m_override);
    if (!fi.isAbsolute() || !fi.isFile() || !fi.isExecutable())
        return finish(tr("SB_SWBCTL=%1 isn't a program (give the full path to a swbctl).").arg(m_override));
    setState("checking");
    const int gen = m_gen;
    probe(m_override, [this, gen](const QString &err, const QString &) {
        if (gen != m_gen)
            return;
        if (err.isEmpty())
            m_program = m_override;
        finish(err.isEmpty() ? QString() : tr("SB_SWBCTL: %1").arg(err));
    });
}

void Swbctl::exec(const QString &program, const QStringList &args, int ms, std::function<void(int, const QByteArray &)> done) {
    auto *p = new QProcess(this);
    auto fired = std::make_shared<bool>(false);
    auto out = std::make_shared<QByteArray>();
    auto answer = [p, done, fired, out](int code) {
        if (*fired)
            return;
        *fired = true;
        p->deleteLater();
        done(code, *out);
    };
    connect(p, &QProcess::readyReadStandardOutput, p, [p, out] {
        *out += p->readAllStandardOutput();
        if (out->size() > (1 << 20))
            p->kill();
    });
    connect(p, &QProcess::readyReadStandardError, p, [p] { p->readAllStandardError(); });
    connect(p, &QProcess::finished, p, [p, out, answer](int code, QProcess::ExitStatus st) {
        *out += p->readAllStandardOutput();
        answer(st == QProcess::NormalExit ? code : -1);
    });
    connect(p, &QProcess::errorOccurred, p, [answer](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            answer(-1);
    });
    QTimer::singleShot(ms, p, [p] { p->kill(); });
    p->start(program, args);
    p->closeWriteChannel();
}

void Swbctl::probe(const QString &path, std::function<void(const QString &, const QString &)> done) {
    exec(path, {"version", "--json"}, 15000, [this, path, done](int code, const QByteArray &out) {
        if (code != 0)
            return done(tr("%1 doesn't run here (exit %2).").arg(QFileInfo(path).fileName()).arg(code), {});
        const QJsonObject o = QJsonDocument::fromJson(out).object();
        const QString v = o.value("version").toString();
        const int schema = o.value("setup_schema").toInt(0);
        if (v.isEmpty())
            return done(tr("%1 didn't say its version.").arg(QFileInfo(path).fileName()), {});
        if (schema != kSetupSchema)
            return done(tr("This swbctl speaks setup protocol %1; this app needs %2.").arg(schema).arg(kSetupSchema), v);
        if (!m_override.isEmpty() && path == m_override) {
            bool ok = false;
            SemVer::compare(v, v, &ok);
            if (!ok && v != "dev")
                return done(tr("Its version (%1) isn't a release or development version.").arg(v), v);
        }
        done({}, v);
    });
}

// a file's identity for "already checked": path, device, inode, change time, size ("" when it
// isn't a regular file)
static QString statKey(const QString &path, qint64 *size = nullptr) {
    struct stat st {};
    if (::stat(QFile::encodeName(path).constData(), &st) != 0 || !S_ISREG(st.st_mode))
        return {};
    if (size)
        *size = st.st_size;
    return QString("%1|%2.%3|%4.%5|%6").arg(path).arg(st.st_dev).arg(st.st_ino).arg(st.st_ctim.tv_sec).arg(st.st_ctim.tv_nsec).arg(st.st_size);
}

bool Swbctl::matches(const QString &path) {
    const Asset *a = asset();
    if (!a)
        return false;
    qint64 size = -1;
    const QString key = statKey(path, &size);
    if (key.isEmpty() || size != a->size)
        return false;
    if (key == m_goodStat)
        return true;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return false;
    QCryptographicHash h(QCryptographicHash::Sha256);
    if (!h.addData(&f) || h.result().toHex() != a->sha256)
        return false;
    if (path == target())
        m_goodStat = key;
    return true;
}

// fsync of a file, and of the directory that names it
static bool syncFile(QFile &f) { return f.flush() && ::fsync(f.handle()) == 0; }
static void syncDir(const QString &dir) {
    const int fd = ::open(QFile::encodeName(dir).constData(), O_RDONLY | O_DIRECTORY);
    if (fd >= 0) {
        ::fsync(fd);
        ::close(fd);
    }
}

// ---------- the managed folder ----------

QString Swbctl::prepareDir() {
    const QByteArray d = QFile::encodeName(m_dir);
    struct stat st {};
    if (::lstat(d.constData(), &st) != 0) {
        if (!QDir().mkpath(m_dir) || ::chmod(d.constData(), 0700) != 0 || ::lstat(d.constData(), &st) != 0)
            return tr("Can't make %1.").arg(m_dir);
    }
    if (!S_ISDIR(st.st_mode))
        return tr("%1 isn't a folder, so Switchboard's tools aren't kept there.").arg(m_dir);
    if (st.st_uid != ::getuid())
        return tr("%1 isn't yours, so Switchboard's tools aren't kept there.").arg(m_dir);
    if (st.st_mode & 022)
        return tr("Others can write to %1, so Switchboard's tools aren't kept there: make it yours alone (chmod 700).").arg(m_dir);
    if ((st.st_mode & 0777) != 0700 && ::chmod(d.constData(), 0700) != 0)
        return tr("Can't make %1 private.").arg(m_dir);
    return {};
}

void Swbctl::removeStaleParts() {
    const QDateTime hourAgo = QDateTime::currentDateTimeUtc().addSecs(-3600);
    for (const QFileInfo &fi : QDir(m_dir).entryInfoList({"*.part"}, QDir::Files | QDir::Hidden | QDir::System))
        if (fi.lastModified().toUTC() < hourAgo)
            QFile::remove(fi.absoluteFilePath());
}

QFile *Swbctl::newPart(const QString &base) {
    auto *f = new QTemporaryFile(m_dir + "/" + base + ".XXXXXX.part");
    f->setAutoRemove(false);
    if (!f->open()) {
        delete f;
        return nullptr;
    }
    return f;
}

void Swbctl::discardPart() {
    if (!m_part)
        return;
    m_part->close();
    m_part->remove();
    delete m_part;
    m_part = nullptr;
}

QString Swbctl::installCopy(const QString &from) {
    if (const QString err = prepareDir(); !err.isEmpty())
        return err;
    QFile in(from);
    QFile *out = newPart("swbctl-" + m_lock.version);
    if (!out || !in.open(QIODevice::ReadOnly)) {
        delete out;
        return tr("Can't copy %1 into %2.").arg(from, m_dir);
    }
    const QString part = out->fileName();
    bool ok = true;
    while (ok && !in.atEnd()) {
        const QByteArray b = in.read(1 << 20);
        ok = !b.isEmpty() && out->write(b) == b.size();
    }
    ok = ok && syncFile(*out);
    out->close();
    delete out;
    if (!ok) {
        QFile::remove(part);
        return tr("Can't copy %1 into %2.").arg(from, m_dir);
    }
    if (const QString err = place(part); !err.isEmpty())
        return err;
    // its release's signature, when the file came with one that vouches for it: swbctl reads
    // <itself>.sig (setup --here puts it beside the server's binary; swbctl checks it before using it)
    QFile::remove(target() + ".sig");
    QFile sig(from + ".sig");
    QByteArray manifest, line;
    if (sig.open(QIODevice::ReadOnly) && parseUpdateSig(sig.read((1 << 20) + 1), &manifest, &line) &&
        checkManifest(manifest, line, m_lock, assetName()).isEmpty() && writeSig(updateSig(manifest, line)).isEmpty())
        m_sigFresh = true; // (without it, sigThenVerify fetches one)
    return {};
}

QString Swbctl::place(const QString &part) {
    if (!matches(part)) {
        QFile::remove(part);
        return tr("The copy of swbctl %1 isn't the file this app pins (its SHA-256 differs): it was removed.").arg(m_lock.version);
    }
    if (::chmod(QFile::encodeName(part).constData(), 0755) != 0) {
        QFile::remove(part);
        return tr("Can't make %1 runnable.").arg(part);
    }
    if (::rename(QFile::encodeName(part).constData(), QFile::encodeName(target()).constData()) != 0) {
        QFile::remove(part);
        return tr("Can't put swbctl in place (%1).").arg(target());
    }
    syncDir(m_dir);
    m_goodStat = statKey(target()); // (the bytes just checked, renamed: the same file)
    m_program = target();
    return {};
}

void Swbctl::sigThenVerify() {
    if (QFileInfo::exists(target() + ".sig") || !m_sourceError.isEmpty())
        return verifyPlaced();
    const int gen = m_gen;
    fetchSignature(m_optionalMs, [this, gen](const QString &err) {
        if (gen != m_gen)
            return;
        if (err.isEmpty() && writeSig(updateSig(m_manifest, m_sigLine)).isEmpty())
            m_sigFresh = true; // (it runs without: setup --here then says so)
        verifyPlaced();
    });
}

void Swbctl::verifySig(std::function<void()> then) {
    m_sigFresh = false;
    const QString sig = target() + ".sig";
    if (!QFileInfo::exists(sig))
        return then();
    const int gen = m_gen;
    exec(target(), {"release", "verify", "--update-sig", sig, target()}, 15000, [this, gen, sig, then](int code, const QByteArray &) {
        if (gen != m_gen)
            return;
        if (code != 0) // (not by a key this very swbctl trusts: of no use to anyone)
            QFile::remove(sig);
        then();
    });
}

void Swbctl::verifyPlaced() {
    const int gen = m_gen;
    const QString path = target();
    probe(path, [this, gen, path](const QString &err, const QString &version) {
        if (gen != m_gen)
            return;
        if (!err.isEmpty())
            return finish(err);
        if (version != m_lock.version) {
            QFile::remove(path);
            QFile::remove(path + ".sig");
            m_goodStat.clear();
            return finish(tr("The pinned swbctl says it is %1, not %2: it was removed.").arg(version, m_lock.version));
        }
        m_program = path;
        auto done = [this, gen, path] {
            if (gen != m_gen)
                return;
            m_program = path;
            cleanOld();
            finish({});
        };
        if (m_sigFresh)
            return verifySig(done);
        done();
    });
}

void Swbctl::cleanOld() {
    // Other versions: one newer than the pin is another app's (a newer build running at the same
    // time), and the newest one older than it this app's previous pin, which an instance that
    // hasn't restarted may still run: both stay. Older ones go, with their signatures; so do
    // signatures whose program is gone.
    QStringList older;
    const QDir dir(m_dir);
    for (const QString &name : dir.entryList({"swbctl-*"}, QDir::Files | QDir::Hidden | QDir::System)) {
        if (name.endsWith(".part") || name.endsWith(".sig"))
            continue;
        const QString v = name.mid(7);
        bool ok = false;
        if (SemVer::compare(v, m_lock.version, &ok) < 0 && ok)
            older << v;
    }
    std::sort(older.begin(), older.end(), [](const QString &a, const QString &b) {
        bool ok = false;
        return SemVer::compare(a, b, &ok) > 0;
    });
    for (qsizetype i = 1; i < older.size(); ++i) { // (older.first() is the previous pin)
        QFile::remove(dir.filePath("swbctl-" + older[i]));
        QFile::remove(dir.filePath("swbctl-" + older[i] + ".sig"));
    }
    for (const QString &name : dir.entryList({"swbctl-*.sig"}, QDir::Files | QDir::Hidden | QDir::System))
        if (!dir.exists(name.chopped(4)))
            QFile::remove(dir.filePath(name));
}

// ---------- the download ----------

static bool loopbackHost(const QString &host) { return host == "localhost" || QHostAddress(host).isLoopback(); }

// the same origin: scheme, host and port (a token goes nowhere else)
static bool sameOrigin(const QUrl &a, const QUrl &b) {
    const auto port = [](const QUrl &u) { return u.port(u.scheme() == "https" ? 443 : u.scheme() == "http" ? 80 : -1); };
    return a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0 && a.host().compare(b.host(), Qt::CaseInsensitive) == 0 && port(a) == port(b);
}

// a network error in a few words (QNetworkReply::errorString() can carry a whole URL, a signed
// one from GitHub's storage included: never shown)
static QString netError(QNetworkReply::NetworkError e) {
    switch (e) {
    case QNetworkReply::ConnectionRefusedError: return Swbctl::tr("the connection was refused");
    case QNetworkReply::HostNotFoundError: return Swbctl::tr("the host wasn't found");
    case QNetworkReply::TimeoutError: return Swbctl::tr("it stopped sending");
    case QNetworkReply::RemoteHostClosedError: return Swbctl::tr("the connection was closed");
    case QNetworkReply::OperationCanceledError: return Swbctl::tr("stopped");
    case QNetworkReply::SslHandshakeFailedError: return Swbctl::tr("its TLS certificate wasn't accepted");
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError: return Swbctl::tr("the network is down");
    default: return Swbctl::tr("network error %1").arg(int(e));
    }
}

QString Swbctl::secure(const QUrl &u) const {
    if (m_source.test) // (a test source: this computer only, its redirects too)
        return (u.scheme() == "http" || u.scheme() == "https") && loopbackHost(u.host()) ? QString()
                                                                                          : tr("redirected to %1, off this computer: refused (a test source)").arg(u.host());
    if (u.scheme() == "https")
        return {};
    return tr("redirected to %1 over %2, not https: refused").arg(u.host(), u.scheme());
}

QString Swbctl::statusError(int status, const QString &what, const QString &repo) {
    if (status == 401 || status == 403)
        return tr("GitHub refused the token (HTTP %1 for %2): it needs read access (Contents: read) to %3.").arg(status).arg(what, repo);
    return tr("HTTP %1 from %2.").arg(status).arg(what);
}

QUrl Swbctl::publicUrl(const QString &name) const {
    return QUrl(m_source.web + "/" + m_lock.repo + "/releases/download/v" + m_lock.version + "/" + name);
}

void Swbctl::download() {
    if (!m_sourceError.isEmpty())
        return finish(m_sourceError);
    m_received = 0;
    m_total = asset()->size;
    setState("downloading");
    const int gen = m_gen;
    // the release's manifest and signature first (small: a release that doesn't name the pinned
    // file is refused before the binary is downloaded), then the binary the same way
    fetchSignature(m_smallMs, [this, gen](const QString &err) {
        if (gen != m_gen)
            return;
        if (!err.isEmpty())
            return downloadFailed(err);
        openPart();
        if (!m_part)
            return downloadFailed(tr("can't write in %1").arg(m_dir));
        const QDeadlineTimer deadline(m_binaryMs);
        auto got = [this, gen](int status, const QByteArray &, const QString &err) {
            if (gen != m_gen)
                return;
            if (!err.isEmpty())
                return downloadFailed(err);
            if (status != 200)
                return downloadFailed(statusError(status, m_apiToken.isEmpty() ? QUrl(m_source.web).host() : tr("the asset"), m_lock.repo));
            downloaded();
        };
        if (m_apiToken.isEmpty())
            return get(publicUrl(assetName()), {}, {}, true, 0, deadline, got);
        const auto it = m_apiAssets.constFind(assetName());
        if (it == m_apiAssets.constEnd())
            return downloadFailed(tr("release v%1 has no file %2.").arg(m_lock.version, assetName()));
        if (!it->toString().startsWith(m_source.api + "/"))
            return downloadFailed(tr("GitHub named an asset outside its API (%1): not sending the token there.").arg(it->host()));
        get(*it, m_apiToken, "application/octet-stream", true, 0, deadline, got, true);
    });
}

void Swbctl::fetchSignature(int ms, std::function<void(const QString &)> done) {
    m_manifest.clear();
    m_sigLine.clear();
    m_apiToken.clear();
    m_apiAssets.clear();
    const int gen = m_gen;
    const QDeadlineTimer deadline(ms);
    auto check = [this, done] { done(checkManifest(m_manifest, m_sigLine, m_lock, assetName())); };
    get(publicUrl(kManifest), {}, {}, false, 0, deadline, [this, gen, deadline, done, check](int status, const QByteArray &body, const QString &err) {
        if (gen != m_gen)
            return;
        if (!err.isEmpty())
            return done(err);
        if (status == 200) {
            m_manifest = body;
            return get(publicUrl(kManifestSig), {}, {}, false, 0, deadline, [this, gen, done, check](int status, const QByteArray &body, const QString &err) {
                if (gen != m_gen)
                    return;
                if (!err.isEmpty())
                    return done(err);
                if (status != 200)
                    return done(tr("%1 (%2)").arg(statusError(status, QUrl(m_source.web).host(), m_lock.repo), kManifestSig));
                m_sigLine = body;
                check();
            });
        }
        if (status != 404)
            return done(statusError(status, QUrl(m_source.web).host(), m_lock.repo));
        // the repository is private (or no such release): the API, with a token
        m_source.token([this, gen, deadline, done, check](const QString &token) {
            if (gen != m_gen)
                return;
            if (token.isEmpty()) {
                if (m_source.test)
                    return done(tr("release %1 of %2 has no public %3 on the test source (SB_RELEASE_TEST_URL gets no token).").arg(m_lock.version, m_lock.repo, kManifest));
                return done(tr("Release %1 of %2 isn't public (the repository is private, or there is no such release). "
                               "Sign in with GitHub's command (gh auth login), or set SB_GITHUB_TOKEN to a token that can read it, then try again; "
                               "or choose the file %3 you downloaded yourself.")
                                .arg(m_lock.version, m_lock.repo, assetName()));
            }
            const QUrl rel(m_source.api + "/repos/" + m_lock.repo + "/releases/tags/" + QString::fromLatin1(QUrl::toPercentEncoding("v" + m_lock.version)));
            get(rel, token, "application/vnd.github+json", false, 0, deadline, [this, gen, token, deadline, done, check](int status, const QByteArray &body, const QString &err) {
                if (gen != m_gen)
                    return;
                if (!err.isEmpty())
                    return done(err);
                if (status == 404)
                    return done(tr("%1 has no release v%2 (or the token can't read the repository).").arg(m_lock.repo, m_lock.version));
                if (status != 200)
                    return done(statusError(status, QUrl(m_source.api).host(), m_lock.repo));
                m_apiToken = token;
                for (const auto &v : QJsonDocument::fromJson(body).object().value("assets").toArray())
                    m_apiAssets.insert(v.toObject().value("name").toString(), QUrl(v.toObject().value("url").toString()));
                apiFile(kManifest, deadline, [this, gen, deadline, done, check](const QByteArray &body, const QString &err) {
                    if (gen != m_gen)
                        return;
                    if (!err.isEmpty())
                        return done(err);
                    m_manifest = body;
                    apiFile(kManifestSig, deadline, [this, gen, done, check](const QByteArray &body, const QString &err) {
                        if (gen != m_gen)
                            return;
                        if (!err.isEmpty())
                            return done(err);
                        m_sigLine = body;
                        check();
                    });
                });
            });
        });
    });
}

// a small file of the release through the API (redirected to its storage, fetched without the token)
void Swbctl::apiFile(const QString &name, QDeadlineTimer deadline, std::function<void(const QByteArray &, const QString &)> done) {
    const auto it = m_apiAssets.constFind(name);
    if (it == m_apiAssets.constEnd())
        return done({}, tr("release v%1 has no file %2.").arg(m_lock.version, name));
    if (!it->toString().startsWith(m_source.api + "/"))
        return done({}, tr("GitHub named an asset outside its API (%1): not sending the token there.").arg(it->host()));
    get(*it, m_apiToken, "application/octet-stream", false, 0, deadline, [this, name, done](int status, const QByteArray &body, const QString &err) {
        if (!err.isEmpty())
            return done({}, err);
        if (status != 200)
            return done({}, tr("%1 (%2)").arg(statusError(status, tr("the asset"), m_lock.repo), name));
        done(body, {});
    }, true);
}

void Swbctl::openPart() {
    discardPart();
    delete m_hash;
    m_part = newPart("swbctl-" + m_lock.version);
    m_hash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_tooBig = m_writeFailed = false;
    m_received = 0;
}

void Swbctl::downloadFailed(const QString &why) {
    discardPart();
    finish(tr("Couldn't get Switchboard's tools (swbctl %1): %2").arg(m_lock.version, why));
}

void Swbctl::downloaded() {
    if (!m_part || m_writeFailed)
        return downloadFailed(tr("can't write in %1").arg(m_dir));
    const Asset *a = asset();
    const bool sized = m_received == a->size && !m_tooBig;
    const bool hashed = m_hash->result().toHex() == a->sha256;
    if (!syncFile(*m_part))
        return downloadFailed(tr("can't write in %1").arg(m_dir));
    m_part->close();
    const QString part = m_part->fileName();
    delete m_part;
    m_part = nullptr;
    if (!sized || !hashed) {
        QFile::remove(part);
        return finish(tr("The downloaded swbctl %1 isn't the file this app pins (%2): it was removed, nothing was run.")
                          .arg(m_lock.version, !sized ? tr("%1 bytes, not %2").arg(m_received).arg(a->size) : tr("its SHA-256 differs")));
    }
    if (const QString err = place(part); !err.isEmpty())
        return finish(err);
    if (const QString err = writeSig(updateSig(m_manifest, m_sigLine)); !err.isEmpty()) {
        QFile::remove(target());
        m_goodStat.clear();
        return finish(err);
    }
    m_sigFresh = true;
    verifyPlaced();
}

void Swbctl::get(const QUrl &url, const QString &token, const QByteArray &accept, bool toFile, int hops, QDeadlineTimer deadline,
                 std::function<void(int, const QByteArray &, const QString &)> done, bool isAsset) {
    const QString host = url.host();
    if (deadline.hasExpired())
        return done(0, {}, tr("%1 took too long").arg(host));
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(m_stallMs);
    if (!token.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    }
    if (!accept.isEmpty())
        req.setRawHeader("Accept", accept);
    QNetworkReply *r = m_net.get(req);
    m_reply = r;
    const int gen = m_gen;
    struct State {
        QByteArray body, location;
        int status = 0;
        bool headed = false, timedOut = false, tooLong = false;
    };
    auto st = std::make_shared<State>();
    QTimer::singleShot(std::max<qint64>(1, deadline.remainingTime()), r, [r, st] {
        st->timedOut = true;
        r->abort();
    });
    // anything but a 200 is answered from its headers: a redirect's or a refusal's body isn't read
    connect(r, &QNetworkReply::metaDataChanged, this, [r, st] {
        if (st->headed)
            return;
        st->headed = true;
        st->status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (st->status != 200) {
            st->location = r->rawHeader("Location");
            r->abort();
        }
    });
    connect(r, &QNetworkReply::readyRead, this, [this, r, gen, toFile, st] {
        if (gen != m_gen || st->status != 200)
            return;
        const QByteArray b = r->readAll();
        if (!toFile) {
            st->body.append(b);
            if (st->body.size() > kMaxSmall) {
                st->tooLong = true;
                r->abort();
            }
            return;
        }
        m_received += b.size();
        if (m_received > asset()->size || m_received > kMaxBinary) {
            m_tooBig = true;
            r->abort();
            return;
        }
        m_hash->addData(b);
        if (!m_part || m_part->write(b) != b.size()) {
            m_writeFailed = true;
            r->abort();
            return;
        }
        emit changed();
    });
    connect(r, &QNetworkReply::finished, this, [this, r, gen, url, host, token, accept, toFile, hops, deadline, done, st, isAsset] {
        r->deleteLater();
        if (gen != m_gen)
            return;
        if (st->timedOut)
            return done(0, {}, tr("%1 took too long").arg(host));
        const int status = st->headed ? st->status : r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300 && status < 400 && status != 304) {
            const QUrl loc = url.resolved(QUrl(QString::fromUtf8(st->location)));
            if (!loc.isValid() || loc.host().isEmpty())
                return done(0, {}, tr("%1 redirected nowhere").arg(host));
            if (hops >= 10)
                return done(0, {}, tr("too many redirects from %1").arg(host));
            if (const QString bad = secure(loc); !bad.isEmpty())
                return done(0, {}, bad);
            if (!token.isEmpty() && !sameOrigin(loc, url)) { // the token never follows a redirect elsewhere
                if (!isAsset)
                    return done(0, {}, tr("redirected away from %1").arg(host));
                return get(loc, {}, accept, toFile, hops + 1, deadline, done); // (an asset's storage: without it)
            }
            return get(loc, token, accept, toFile, hops + 1, deadline, done, isAsset);
        }
        if (status == 200 && toFile && m_writeFailed)
            return done(0, {}, tr("can't write in %1").arg(m_dir));
        if (status == 200 && toFile && m_tooBig)
            return done(200, {}, {}); // (downloaded() says it is too big)
        if (status == 200 && st->tooLong)
            return done(0, {}, tr("%1's answer is too long").arg(host));
        if (status == 200 && r->error() != QNetworkReply::NoError)
            return done(0, {}, tr("the download from %1 broke off: %2").arg(host, netError(r->error())));
        if (status == 0)
            return done(0, {}, tr("downloading from %1: %2").arg(host, netError(r->error())));
        done(status, st->body, {});
    });
}

void Swbctl::chooseFile(const QUrl &file) {
    if (m_busy)
        return;
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    if (m_lock.problem.isEmpty() && asset() && QFileInfo(path).isFile() && matches(path)) {
        m_busy = true;
        ++m_gen;
        m_sigFresh = false;
        setState("checking");
        if (const QString err = installCopy(path); !err.isEmpty())
            return finish(err);
        return sigThenVerify();
    }
    m_error = tr("%1 isn't swbctl %2 for this computer (linux/%3): its SHA-256 isn't the one this app pins.")
                  .arg(QFileInfo(path).fileName(), m_lock.version, m_arch);
    m_state = "failed";
    emit changed();
}

// ---------- a run of swbctl ----------

SwbctlRun *Swbctl::run(const QStringList &args, int totalMs, int idleMs, QObject *parent) const {
    return new SwbctlRun(m_program, args, totalMs, idleMs, parent);
}

static int s_stopGraceMs = 10000;
static bool s_quitting = false; // (SwbctlRun::quitting is waiting: a run started now is stopped and waited for too)
static QList<QPointer<SwbctlRun>> &liveRuns() {
    static QList<QPointer<SwbctlRun>> runs;
    return runs;
}

void SwbctlRun::setStopGraceMs(int ms) { s_stopGraceMs = ms; }

SwbctlRun::SwbctlRun(const QString &program, const QStringList &args, int totalMs, int idleMs, QObject *parent)
    : QObject(parent), m_p(new QProcess(this)), m_idleMs(idleMs) {
    static bool hooked = false;
    if (!hooked && QCoreApplication::instance()) {
        hooked = true;
        QObject::connect(QCoreApplication::instance(), &QCoreApplication::aboutToQuit, &SwbctlRun::quitting);
    }
    liveRuns() << this;
    m_p->setProgram(program);
    m_p->setArguments(args);
    connect(m_p, &QProcess::readyReadStandardOutput, this, &SwbctlRun::onOutput);
    connect(m_p, &QProcess::readyReadStandardError, this, [this] { // (drained as it comes; its tail kept)
        m_err += m_p->readAllStandardError();
        if (m_err.size() > 8192)
            m_err = m_err.right(4096);
    });
    connect(m_p, &QProcess::finished, this, [this](int code, QProcess::ExitStatus st) {
        onOutput();
        if (!m_buf.trimmed().isEmpty() && m_buf.size() <= kMaxLine) // (a last line without its newline)
            line(m_buf);
        m_buf.clear();
        if (m_stopped)
            end(code, m_stopWhy);
        else if (!m_end) {
            const QString tail = stderrTail().right(300);
            const QString why = st == QProcess::CrashExit ? tr("swbctl stopped without finishing (it crashed)") : tr("swbctl stopped without finishing (exit %1)").arg(code);
            end(code, tail.isEmpty() ? why : why + ": " + tail);
        }
        else
            end(code, {});
        deleteLater();
    });
    connect(m_p, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        end(-1, tr("Couldn't run swbctl (%1).").arg(m_p->program()));
        deleteLater();
    });
    if (totalMs > 0)
        QTimer::singleShot(totalMs, this, [this, totalMs] {
            if (running())
                fail(tr("swbctl didn't finish in %1 min: stopped.").arg(qMax(1, (totalMs + 59999) / 60000)));
        });
    if (idleMs > 0) {
        m_idle = new QTimer(this);
        m_idle->setSingleShot(true);
        m_idle->setInterval(idleMs);
        connect(m_idle, &QTimer::timeout, this, [this] {
            if (running())
                fail(tr("swbctl said nothing for %1 s: stopped.").arg(qMax(1, (m_idleMs + 999) / 1000)));
        });
    }
}

SwbctlRun::~SwbctlRun() {
    liveRuns().removeAll(this);
    if (m_p->state() != QProcess::NotRunning) { // (its parent went: a moment for swbctl's clean-up)
        m_p->disconnect(this);
        if (!m_stopped)
            m_p->terminate();
        if (!m_p->waitForFinished(3000))
            m_p->kill();
        m_p->waitForFinished(1000);
    }
}

void SwbctlRun::start() {
    m_p->start();
    if (m_idle)
        m_idle->start();
    if (s_quitting) { // (started while the app quits: stopped at once, and quitting() waits for it)
        m_stopped = true;
        m_p->closeWriteChannel();
        m_p->terminate();
    }
}

bool SwbctlRun::running() const { return m_p->state() != QProcess::NotRunning; }

QString SwbctlRun::stderrTail() const { return QString::fromUtf8(m_err).trimmed(); }

void SwbctlRun::write(const QJsonObject &line) {
    if (!running() || m_stopped)
        return;
    QByteArray b = QJsonDocument(line).toJson(QJsonDocument::Compact) + "\n";
    m_p->write(b);
    b.fill('\0');
}

void SwbctlRun::closeInput() { m_p->closeWriteChannel(); }

void SwbctlRun::stop(const QString &why) {
    if (m_stopped)
        return;
    m_stopped = true;
    m_stopWhy = why;
    if (!running())
        return;
    // SIGTERM: swbctl stops the work there too and says where it stopped; killed if it lingers
    m_p->closeWriteChannel();
    m_p->terminate();
    QTimer::singleShot(s_stopGraceMs, m_p, [p = m_p] { p->kill(); });
}

void SwbctlRun::quitting() {
    // the app quits: runs still going, and stopped ones finishing, get a moment (swbctl cleans
    // up on the other computer when it gets SIGTERM), then whatever is left is killed
    QElapsedTimer t;
    t.start();
    s_quitting = true;
    // passes until none is left: one that ends may start another (its handler runs inside the
    // wait), which joins the next pass; 3 s in all, then whatever is left is killed
    for (bool any = true; any;) {
        any = false;
        const auto runs = liveRuns();
        for (const auto &r : runs)
            if (r && r->running() && !r->m_stopped) {
                r->m_stopped = true;
                r->m_p->terminate();
            }
        for (const auto &r : runs) {
            if (!r || !r->running())
                continue;
            any = true;
            if (!r->m_p->waitForFinished(int(std::max<qint64>(1, 3000 - t.elapsed()))))
                r->m_p->kill();
        }
        if (t.elapsed() >= 3000) {
            for (const auto &r : liveRuns())
                if (r && r->running()) {
                    r->m_p->kill();
                    r->m_p->waitForFinished(100);
                }
            break;
        }
    }
    s_quitting = false;
}

void SwbctlRun::onOutput() {
    if (m_over) { // (it's ending: what it still says counts for nothing, and isn't kept)
        m_p->readAllStandardOutput();
        m_buf.clear();
        return;
    }
    m_buf += m_p->readAllStandardOutput();
    if (m_idle && running())
        m_idle->start();
    for (qsizetype nl; !m_over && (nl = m_buf.indexOf('\n')) >= 0;) {
        const QByteArray l = m_buf.left(nl);
        m_buf.remove(0, nl + 1);
        if (l.size() > kMaxLine)
            return fail(tr("swbctl sent a line longer than 1 MiB: that isn't the setup protocol."));
        line(l);
    }
    if (m_buf.size() > kMaxLine)
        fail(tr("swbctl sent a line longer than 1 MiB: that isn't the setup protocol."));
}

void SwbctlRun::line(const QByteArray &raw) {
    if (m_over || m_end)
        return; // (after the end, or after it failed: nothing more counts)
    const QByteArray l = raw.trimmed();
    if (l.isEmpty())
        return;
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(l, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject())
        return; // (not an event)
    const QJsonObject e = doc.object();
    const QString type = e.value("type").toString();
    if (!m_hello) {
        if (type != "hello")
            return fail(tr("swbctl didn't start with the setup protocol's hello."));
        if (e.value("schema").toInt() != Swbctl::kSetupSchema)
            return fail(tr("This swbctl speaks setup protocol %1; this app needs %2.").arg(e.value("schema").toInt()).arg(Swbctl::kSetupSchema));
        m_hello = true;
    }
    if (type == "done" || type == "error")
        m_end = true;
    emit event(e);
}

void SwbctlRun::fail(const QString &why) {
    if (m_over)
        return;
    end(-1, why);
    stop(why);
}

void SwbctlRun::end(int code, const QString &error) {
    if (m_over)
        return;
    m_over = true;
    if (m_idle)
        m_idle->stop();
    emit over(code, error);
}
