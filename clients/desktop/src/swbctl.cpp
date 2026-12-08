#include "swbctl.h"

#include "semver.h"

#include <QCoreApplication>
#include <QCryptographicHash>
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
#include <QTimer>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

static bool syncFile(QFile &f);
static void syncDir(const QString &dir);

// The setup protocol's schema this app reads (docs/site/reference/setup-protocol.md).
static const int kSetupSchema = 1;
static const qint64 kMaxBinary = 512LL << 20; // (a swbctl is ~40 MB)
static const int kStallMs = 60000;            // a download that sends nothing this long is given up

Swbctl::Swbctl(QObject *parent) : QObject(parent) {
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
    delete m_part;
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
    const QString sigPart = target() + ".sig.part";
    QFile s(sigPart);
    if (!s.open(QIODevice::WriteOnly | QIODevice::Truncate) || s.write(content) != content.size() || !syncFile(s)) {
        s.remove();
        return tr("Can't write %1.").arg(sigPart);
    }
    s.close();
    if (::rename(QFile::encodeName(sigPart).constData(), QFile::encodeName(target() + ".sig").constData()) != 0) {
        QFile::remove(sigPart);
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

void Swbctl::finish(const QString &err) {
    m_busy = false;
    m_error = err;
    m_state = err.isEmpty() ? "ready" : "failed";
    if (!err.isEmpty())
        m_program.clear();
    emit changed();
    const auto waiting = m_waiting;
    m_waiting.clear();
    for (const auto &w : waiting)
        w(err);
}

void Swbctl::start() {
    ++m_gen;
    m_error.clear();
    if (!m_override.isEmpty())
        return useOverride();
    if (!m_lock.problem.isEmpty())
        return finish(m_lock.problem);
    if (m_arch.isEmpty())
        return finish(tr("Switchboard's tools exist for x86_64 and arm64 computers only, not this one (%1).").arg(QSysInfo::currentCpuArchitecture()));
    if (!asset())
        return finish(tr("This app pins no swbctl for this computer's CPU (%1).").arg(m_arch));
    setState("checking");
    const QString t = target();
    if (QFileInfo::exists(t)) {
        if (matches(t)) {
            m_program = t;
            checkPlacedSig();
            return verifyPlaced();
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

void Swbctl::probe(const QString &path, std::function<void(const QString &, const QString &)> done) {
    auto *p = new QProcess(this);
    auto fired = std::make_shared<bool>(false);
    auto answer = [p, done, fired](const QString &err, const QString &version) {
        if (*fired)
            return;
        *fired = true;
        p->deleteLater();
        done(err, version);
    };
    connect(p, &QProcess::finished, p, [this, p, answer, path](int code, QProcess::ExitStatus st) {
        if (st != QProcess::NormalExit || code != 0)
            return answer(tr("%1 doesn't run here: %2").arg(QFileInfo(path).fileName(), QString::fromUtf8(p->readAllStandardError()).trimmed().right(200)), {});
        const QJsonObject o = QJsonDocument::fromJson(p->readAllStandardOutput()).object();
        const QString v = o.value("version").toString();
        const int schema = o.value("setup_schema").toInt(0);
        if (v.isEmpty())
            return answer(tr("%1 didn't say its version.").arg(QFileInfo(path).fileName()), {});
        if (schema != kSetupSchema)
            return answer(tr("This swbctl speaks setup protocol %1; this app needs %2.").arg(schema).arg(kSetupSchema), v);
        if (!m_override.isEmpty() && path == m_override) {
            bool ok = false;
            SemVer::compare(v, v, &ok);
            if (!ok && v != "dev")
                return answer(tr("Its version (%1) isn't a release or development version.").arg(v), v);
        }
        answer({}, v);
    });
    connect(p, &QProcess::errorOccurred, p, [answer, path](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart)
            answer(tr("%1 can't be run.").arg(path), {});
    });
    QTimer::singleShot(15000, p, [p] { p->kill(); });
    p->start(path, {"version", "--json"});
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

QString Swbctl::installCopy(const QString &from) {
    if (!QDir().mkpath(m_dir))
        return tr("Can't make %1.").arg(m_dir);
    const QString part = target() + ".part";
    QFile::remove(part);
    QFile in(from), out(part);
    if (!in.open(QIODevice::ReadOnly) || !out.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return tr("Can't copy %1 to %2.").arg(from, part);
    while (!in.atEnd()) {
        const QByteArray b = in.read(1 << 20);
        if (b.isEmpty() || out.write(b) != b.size()) {
            out.remove();
            return tr("Can't copy %1 to %2.").arg(from, part);
        }
    }
    if (!syncFile(out)) {
        out.remove();
        return tr("Can't write %1.").arg(part);
    }
    out.close();
    if (const QString err = place(part); !err.isEmpty())
        return err;
    // its release's signature, when the file came with one that vouches for it: swbctl reads
    // <itself>.sig (setup --here puts it beside the server's binary; swbctl checks it before using it)
    QFile::remove(target() + ".sig");
    QFile sig(from + ".sig");
    QByteArray manifest, line;
    if (sig.open(QIODevice::ReadOnly) && parseUpdateSig(sig.read((1 << 20) + 1), &manifest, &line) &&
        checkManifest(manifest, line, m_lock, assetName()).isEmpty())
        writeSig(updateSig(manifest, line)); // (without it, sigThenVerify fetches one)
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
    fetchSignature([this, gen](const QString &err) {
        if (gen != m_gen)
            return;
        if (err.isEmpty())
            writeSig(updateSig(m_manifest, m_sigLine)); // (it runs without: setup --here then says so)
        verifyPlaced();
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
        cleanOld();
        finish({});
    });
}

void Swbctl::cleanOld() {
    const QString keep = "swbctl-" + m_lock.version;
    for (const QFileInfo &fi : QDir(m_dir).entryInfoList({"swbctl-*"}, QDir::Files | QDir::Hidden | QDir::System))
        if (fi.fileName() != keep && fi.fileName() != keep + ".sig")
            QFile::remove(fi.absoluteFilePath());
}

// ---------- the download ----------

QString Swbctl::secure(const QUrl &u) const {
    if (u.scheme() == "https" || (m_source.test && u.scheme() == "http"))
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
    if (!QDir().mkpath(m_dir))
        return finish(tr("Can't make %1.").arg(m_dir));
    for (const QFileInfo &fi : QDir(m_dir).entryInfoList({"*.part"}, QDir::Files | QDir::Hidden)) // (an earlier run's)
        QFile::remove(fi.absoluteFilePath());
    m_received = 0;
    m_total = asset()->size;
    setState("downloading");
    const int gen = m_gen;
    // the release's manifest and signature first (small: a release that doesn't name the pinned
    // file is refused before the binary is downloaded), then the binary the same way
    fetchSignature([this, gen](const QString &err) {
        if (gen != m_gen)
            return;
        if (!err.isEmpty())
            return downloadFailed(err);
        openPart();
        if (!m_apiToken.isEmpty()) {
            const auto it = m_apiAssets.constFind(assetName());
            if (it == m_apiAssets.constEnd())
                return downloadFailed(tr("release v%1 has no file %2.").arg(m_lock.version, assetName()));
            return getAsset(*it, m_apiToken);
        }
        get(publicUrl(assetName()), {}, {}, true, 0, [this, gen](int status, const QByteArray &, const QString &err) {
            if (gen != m_gen)
                return;
            if (!err.isEmpty())
                return downloadFailed(err);
            if (status != 200)
                return downloadFailed(statusError(status, QUrl(m_source.web).host(), m_lock.repo));
            downloaded();
        });
    });
}

void Swbctl::fetchSignature(std::function<void(const QString &)> done) {
    m_manifest.clear();
    m_sigLine.clear();
    m_apiToken.clear();
    m_apiAssets.clear();
    const int gen = m_gen;
    auto check = [this, done] { done(checkManifest(m_manifest, m_sigLine, m_lock, assetName())); };
    get(publicUrl(kManifest), {}, {}, false, 0, [this, gen, done, check](int status, const QByteArray &body, const QString &err) {
        if (gen != m_gen)
            return;
        if (!err.isEmpty())
            return done(err);
        if (status == 200) {
            m_manifest = body;
            return get(publicUrl(kManifestSig), {}, {}, false, 0, [this, gen, done, check](int status, const QByteArray &body, const QString &err) {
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
        m_source.token([this, gen, done, check](const QString &token) {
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
            get(rel, token, "application/vnd.github+json", false, 0, [this, gen, token, done, check](int status, const QByteArray &body, const QString &err) {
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
                apiFile(kManifest, [this, gen, done, check](const QByteArray &body, const QString &err) {
                    if (gen != m_gen)
                        return;
                    if (!err.isEmpty())
                        return done(err);
                    m_manifest = body;
                    apiFile(kManifestSig, [this, gen, done, check](const QByteArray &body, const QString &err) {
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
void Swbctl::apiFile(const QString &name, std::function<void(const QByteArray &, const QString &)> done) {
    const auto it = m_apiAssets.constFind(name);
    if (it == m_apiAssets.constEnd())
        return done({}, tr("release v%1 has no file %2.").arg(m_lock.version, name));
    if (!it->toString().startsWith(m_source.api + "/"))
        return done({}, tr("GitHub named an asset outside its API (%1): not sending the token there.").arg(it->host()));
    get(*it, m_apiToken, "application/octet-stream", false, 0, [this, name, done](int status, const QByteArray &body, const QString &err) {
        if (!err.isEmpty())
            return done({}, err);
        if (status != 200)
            return done({}, tr("%1 (%2)").arg(statusError(status, tr("the asset"), m_lock.repo), name));
        done(body, {});
    }, true);
}

void Swbctl::openPart() {
    delete m_part;
    delete m_hash;
    m_part = new QFile(target() + ".part");
    m_hash = new QCryptographicHash(QCryptographicHash::Sha256);
    m_tooBig = false;
    m_received = 0;
    m_part->open(QIODevice::WriteOnly | QIODevice::Truncate);
}

void Swbctl::downloadFailed(const QString &why) {
    if (m_part) {
        m_part->close();
        m_part->remove();
    }
    delete m_part;
    m_part = nullptr;
    finish(tr("Couldn't get Switchboard's tools (swbctl %1): %2").arg(m_lock.version, why));
}

void Swbctl::downloaded() {
    if (!m_part || !m_part->isOpen())
        return downloadFailed(tr("can't write %1").arg(target() + ".part"));
    const Asset *a = asset();
    const bool sized = m_received == a->size && !m_tooBig;
    const bool hashed = m_hash->result().toHex() == a->sha256;
    if (!syncFile(*m_part)) {
        return downloadFailed(tr("can't write %1").arg(m_part->fileName()));
    }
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
    verifyPlaced();
}

// the asset through the API: GitHub redirects it to a signed storage URL, fetched in a request
// of its own, without the token (the token goes to the API only)
void Swbctl::getAsset(const QUrl &url, const QString &token) {
    if (!url.toString().startsWith(m_source.api + "/"))
        return downloadFailed(tr("GitHub named an asset outside its API (%1): not sending the token there.").arg(url.host()));
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(kStallMs);
    req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
    req.setRawHeader("Accept", "application/octet-stream");
    req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    QNetworkReply *r = m_net.get(req);
    m_reply = r;
    const int gen = m_gen;
    // (a 200 straight away is the binary itself)
    connect(r, &QNetworkReply::readyRead, this, [this, r, gen] {
        if (gen != m_gen || r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
            return;
        const QByteArray b = r->readAll();
        m_received += b.size();
        if (m_received > asset()->size) {
            m_tooBig = true;
            r->abort();
            return;
        }
        m_hash->addData(b);
        m_part->write(b);
        emit changed();
    });
    connect(r, &QNetworkReply::finished, this, [this, r, gen] {
        r->deleteLater();
        if (gen != m_gen)
            return;
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status == 200 && !m_tooBig) {
            if (r->error() != QNetworkReply::NoError)
                return downloadFailed(tr("the download broke off: %1").arg(r->errorString()));
            return downloaded();
        }
        if (m_tooBig)
            return downloaded(); // (says so)
        if (status >= 300 && status < 400) {
            const QUrl loc = r->url().resolved(QUrl(QString::fromUtf8(r->rawHeader("Location"))));
            if (!loc.isValid() || loc.isEmpty())
                return downloadFailed(tr("GitHub's redirect for the asset has no location."));
            if (const QString bad = secure(loc); !bad.isEmpty())
                return downloadFailed(tr("GitHub's asset: %1").arg(bad));
            openPart();
            return get(loc, {}, {}, true, 0, [this, gen, loc](int status, const QByteArray &, const QString &err) {
                if (gen != m_gen)
                    return;
                if (!err.isEmpty())
                    return downloadFailed(err);
                if (status != 200)
                    return downloadFailed(statusError(status, loc.host(), m_lock.repo));
                downloaded();
            });
        }
        if (r->error() != QNetworkReply::NoError && status == 0)
            return downloadFailed(tr("downloading from GitHub: %1").arg(r->errorString()));
        downloadFailed(statusError(status, tr("the asset"), m_lock.repo));
    });
}

void Swbctl::get(const QUrl &url, const QString &token, const QByteArray &accept, bool toFile, int hops,
                 std::function<void(int, const QByteArray &, const QString &)> done, bool isAsset) {
    QNetworkRequest req(url);
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    req.setTransferTimeout(kStallMs);
    if (!token.isEmpty()) {
        req.setRawHeader("Authorization", "Bearer " + token.toUtf8());
        req.setRawHeader("X-GitHub-Api-Version", "2022-11-28");
    }
    if (!accept.isEmpty())
        req.setRawHeader("Accept", accept);
    QNetworkReply *r = m_net.get(req);
    m_reply = r;
    const int gen = m_gen;
    auto body = std::make_shared<QByteArray>();
    connect(r, &QNetworkReply::readyRead, this, [this, r, gen, toFile, body] {
        if (gen != m_gen || r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200)
            return;
        const QByteArray b = r->readAll();
        if (!toFile) {
            body->append(b);
            if (body->size() > (4 << 20))
                r->abort();
            return;
        }
        m_received += b.size();
        if (m_received > asset()->size || m_received > kMaxBinary) {
            m_tooBig = true;
            r->abort();
            return;
        }
        m_hash->addData(b);
        m_part->write(b);
        emit changed();
    });
    connect(r, &QNetworkReply::finished, this, [this, r, gen, url, token, accept, toFile, hops, done, body, isAsset] {
        r->deleteLater();
        if (gen != m_gen)
            return;
        const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 300 && status < 400 && status != 304) {
            const QUrl loc = r->url().resolved(QUrl(QString::fromUtf8(r->rawHeader("Location"))));
            if (hops >= 10)
                return done(0, {}, tr("too many redirects from %1").arg(url.host()));
            if (const QString bad = secure(loc); !bad.isEmpty())
                return done(0, {}, bad);
            if (!token.isEmpty() && loc.host() != url.host()) { // the token never follows a redirect elsewhere
                if (!isAsset)
                    return done(0, {}, tr("redirected away from %1").arg(url.host()));
                return get(loc, {}, accept, toFile, hops + 1, done); // (an asset's storage: without it)
            }
            return get(loc, token, accept, toFile, hops + 1, done, isAsset);
        }
        if (status == 200 && m_tooBig && toFile)
            return done(200, {}, {}); // (downloaded() says it is too big)
        if (status == 200 && r->error() != QNetworkReply::NoError)
            return done(0, {}, tr("the download from %1 broke off: %2").arg(url.host(), r->errorString()));
        if (status == 0)
            return done(0, {}, tr("downloading from %1: %2").arg(url.host(), r->errorString()));
        if (status == 200 && !toFile && body->size() > (4 << 20))
            return done(0, {}, tr("%1's answer is too long").arg(url.host()));
        done(status, *body, {});
    });
}

void Swbctl::chooseFile(const QUrl &file) {
    if (m_busy)
        return;
    const QString path = file.isLocalFile() ? file.toLocalFile() : file.toString();
    if (m_lock.problem.isEmpty() && asset() && QFileInfo(path).isFile() && matches(path)) {
        m_busy = true;
        ++m_gen;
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
