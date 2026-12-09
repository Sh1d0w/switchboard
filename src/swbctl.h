#pragma once

#include <QDeadlineTimer>
#include <QHash>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QUrl>
#include <functional>

class QNetworkReply;
class QFile;
class QTimer;

// One swbctl command that speaks the setup protocol (`--json`, switchboard-core: docs/site/reference/
// setup-protocol.md), as every caller in the app reads it: one NDJSON line at a time (a line is
// at most 1 MiB: more without a newline ends the run), `hello` first with this app's schema,
// nothing after `done` or `error`, lines that aren't JSON objects skipped. stderr is drained as it
// comes, its tail kept for messages. A total deadline and an idle one (nothing said for that
// long) end it too. stop() lets swbctl clean up (SIGTERM: it stops the work on the other computer
// and says where), then SIGKILL after a grace; when the app quits, runs still going (stopped ones
// too) get a moment to finish. over() comes once; the run deletes itself when the process is gone.
class SwbctlRun : public QObject {
    Q_OBJECT
    friend class SwitchboardTests;
public:
    static constexpr qsizetype kMaxLine = 1 << 20;
    // totalMs, idleMs: 0 for none
    SwbctlRun(const QString &program, const QStringList &args, int totalMs, int idleMs, QObject *parent);
    ~SwbctlRun() override;
    void start();
    // one line on swbctl's stdin (it stays open: its end would answer every later question "none").
    // The app's copy of the line is overwritten once handed over; QProcess keeps its own until
    // written, and the caller's QString/QJsonObject copies are theirs (Qt gives no way to wipe them).
    void write(const QJsonObject &line);
    void closeInput();
    // ends it: over() then says why ("" stays quiet: the caller gave up on it)
    void stop(const QString &why = {});
    QString stderrTail() const;
    bool running() const;
    static void setStopGraceMs(int ms); // (tests)
signals:
    void event(const QJsonObject &e);
    // once: error "" when swbctl said done or error (the event says how it went), else why not
    void over(int code, const QString &error);
private:
    void onOutput();
    void line(const QByteArray &raw);
    void fail(const QString &why);
    void end(int code, const QString &error);
    static void quitting();
    class QProcess *m_p;
    QByteArray m_buf, m_err;
    bool m_hello = false, m_end = false, m_over = false, m_stopped = false;
    QString m_stopWhy;
    QTimer *m_idle = nullptr;
    int m_idleMs = 0;
};

// swbctl, the Switchboard program the app drives: it sets servers and machines up (`swbctl
// setup … --json`), and fetches the release the app updates servers to (`swbctl release fetch`).
// The app pins one exact release in swbctl.lock (compiled in): its version and each CPU's
// SHA-256. ensure() makes sure that very file is here, looking in order at
//
//   SB_SWBCTL                    a swbctl to use as it is (development and tests; any SemVer or
//                                dev version that speaks setup schema 1);
//   the managed copy             $XDG_DATA_HOME/switchboard-desktop/bin/swbctl-<version>, used
//                                when its SHA-256 is the lock's;
//   the package's seed           /usr/lib/switchboard/swbctl (beside the app's ../lib too),
//                                copied in when its SHA-256 is the lock's;
//   a download                   the release's swbctl-linux-<arch> from GitHub: the public URL,
//                                then (the repository is private) the API with the user's token
//                                (SB_GITHUB_TOKEN, GH_TOKEN, `gh auth token`), as swbctl's own
//                                internal/release/source.go does; to swbctl-<version>.XXXXXX.part
//                                (a name of its own), checked against the lock, then renamed
//                                into place;
//   a file the user picks        chooseFile(), checked the same way.
//
// Never a swbctl from PATH (any version), never the server's data directory. Whatever the path,
// the copy runs only after its SHA-256 matched and `swbctl version --json` says the pinned version.
class Swbctl : public QObject {
    Q_OBJECT
    // "" (not looked at yet) | "checking" | "downloading" | "ready" | "failed"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(qint64 received READ received NOTIFY changed)
    Q_PROPERTY(qint64 total READ total NOTIFY changed) // -1 while unknown
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // a file can be picked instead (the pinned release has a hash for this computer's CPU)
    Q_PROPERTY(bool canChoose READ canChoose NOTIFY changed)
    Q_PROPERTY(QString version READ version CONSTANT) // the pinned release
    // the development settings in force (SB_SWBCTL, SB_SWBCTL_LOCK, SB_RELEASE_TEST_URL), one
    // line each naming its path, for a notice in Settings → Server ("" when none is set)
    Q_PROPERTY(QString devNotice READ devNotice NOTIFY changed)
public:
    // swbctl.lock: {"version": "1.0.0", "repo": "Sh1d0w/switchboard-core",
    //               "assets": {"swbctl-linux-amd64": {"sha256": "…", "size": n}, …}}
    struct Asset {
        QByteArray sha256; // lower-case hex
        qint64 size = -1;
    };
    struct Lock {
        QString version, repo;
        QHash<QString, Asset> assets;
        QString problem; // why it can't be used ("" when it can)
    };
    // where releases come from: https://github.com and https://api.github.com, or the test
    // server SB_RELEASE_TEST_URL names (on this computer only; plain http allowed; no token)
    struct Source {
        QString web, api;
        bool test = false;
        // the token for the API, asked once, only after the public URL answered 404; done("")
        // when there is none
        std::function<void(std::function<void(const QString &)>)> token;
    };

    explicit Swbctl(QObject *parent = nullptr);
    ~Swbctl() override;
    static Swbctl *shared(); // the app's (main.cpp and the tests use the same)

    static Lock parseLock(const QByteArray &json);
    // the lock compiled into the app (:/swbctl.lock), or the file SB_SWBCTL_LOCK names (development)
    static Lock compiledLock();
    static QString ownArch();    // amd64 | arm64 | "" (another CPU)
    static QString managedDir(); // $XDG_DATA_HOME/switchboard-desktop/bin
    // GitHub, or SB_RELEASE_TEST_URL's server; err says why that setting is refused
    static Source defaultSource(QString *err);
    // the first of SB_GITHUB_TOKEN, GH_TOKEN and `gh auth token --hostname github.com`
    static void userToken(QObject *context, std::function<void(const QString &)> done);

    // The release's signature beside the managed copy: swbctl-<v>.sig, what `swbctl release
    // fetch` writes as swbctl.sig ({"manifest": <manifest.json's bytes in base64>, "signature":
    // <manifest.json.sig's line>}), so `setup server --here` finds it beside the program and needs
    // no download of its own. swbctl checks the signature; the app checks what it can without
    // the release keys: the manifest is the pinned version's and names the pinned file for this
    // CPU (the lock's SHA-256 and size), and the signature has a signature's shape.
    // checkManifest says why not ("" when it is).
    static QString checkManifest(const QByteArray &manifest, const QByteArray &sigLine, const Lock &lock, const QString &asset);
    static QByteArray updateSig(const QByteArray &manifest, const QByteArray &sigLine);
    static bool parseUpdateSig(const QByteArray &sig, QByteArray *manifest, QByteArray *sigLine);

    QString state() const { return m_state; }
    qint64 received() const { return m_received; }
    qint64 total() const { return m_total; }
    QString error() const { return m_error; }
    bool canChoose() const;
    QString version() const { return m_lock.version; }
    static constexpr int kSetupSchema = 1; // the setup protocol's schema this app reads
    // a run of the pinned swbctl (program()) with args, as SwbctlRun reads it
    SwbctlRun *run(const QStringList &args, int totalMs, int idleMs, QObject *parent) const;
    QString devNotice() const;
    const Lock &lock() const { return m_lock; }

    // for tests (and nothing else): what the app would otherwise take from the build and the
    // environment
    void setLock(const Lock &lock);
    void setDir(const QString &dir);
    void setSource(const Source &source);
    void setSeeds(const QStringList &seeds);
    void setOverride(const QString &path); // SB_SWBCTL
    void setLockPath(const QString &path);  // SB_SWBCTL_LOCK (for the notice)

    // a swbctl to run, as pinned; done("") once program() is it, or done(why not). Callbacks
    // that come while it is under way are answered together.
    void ensure(std::function<void(const QString &)> done);
    QString program() const { return m_program; }
    // whether the app runs the swbctl it pins (not SB_SWBCTL's): decided by the override alone, so a
    // failed fetch that cleared the program doesn't make it look unpinned (and skip the check)
    bool pinned() const { return m_override.isEmpty(); }

    Q_INVOKABLE void retry(); // ensure() again, from the QML
    // stops getting the tools (a download, a check): ensure()'s callers hear "stopped"
    Q_INVOKABLE void cancel();
    // (tests) how long a download may stall, a binary take, a small file take, and an optional
    // signature take
    void setTimeouts(int stallMs, int binaryMs, int smallMs, int optionalMs);
    // a swbctl the user downloaded: used when it is the pinned file for this computer
    Q_INVOKABLE void chooseFile(const QUrl &file);

signals:
    void changed();

private:
    void start();
    void finish(const QString &err);
    // the managed folder: made private (0700); refused when it isn't the user's own, or others
    // can write to it ("" or why not)
    QString prepareDir();
    void removeStaleParts(); // (.part files nobody wrote to for an hour: another run's are fresh)
    // a new file beside the managed copy, for bytes before they're checked and renamed into
    // place: a name of its own (two app instances may fetch at once), created exclusively
    // (O_CREAT|O_EXCL: never an existing file or a link); nullptr when it can't be made
    QFile *newPart(const QString &base);
    void discardPart();
    // a short program run: done(exit code, or -1 when it crashed, couldn't start or ran past ms;
    // stdout)
    void exec(const QString &program, const QStringList &args, int ms, std::function<void(int, const QByteArray &)> done);
    void setState(const QString &state);
    // `swbctl version --json` of path; done(error, the version)
    void probe(const QString &path, std::function<void(const QString &, const QString &)> done);
    void useOverride();
    // path's SHA-256 and size are the lock's for this CPU (path's stat is remembered once it was)
    bool matches(const QString &path);
    // copies from (and from.sig beside it, when it vouches for the pinned file) into the managed
    // copy, atomically
    QString installCopy(const QString &from);
    // the managed copy (just placed, or already there): its signature fetched when there is none
    // (briefly: a failure leaves it without, and setup --here then warns), then checked
    void sigThenVerify();
    // a signature just written: `swbctl release verify --update-sig` checks it once (its key);
    // removed when it doesn't verify
    void verifySig(std::function<void()> then);
    // swbctl-<v>.sig, atomically ("" or why not)
    QString writeSig(const QByteArray &content);
    // whether the managed copy's .sig is one for the pinned file (a stale one is removed)
    void checkPlacedSig();
    // the .part in place: checked, chmod 755, fsync'd, renamed over the managed copy
    QString place(const QString &part);
    void verifyPlaced();
    void cleanOld();
    QString target() const;
    const Asset *asset() const;
    QString assetName() const { return "swbctl-linux-" + m_arch; }

    // the download (source.go's three kinds of request)
    void download();
    void openPart();
    void downloadFailed(const QString &why);
    void downloaded();
    // the release's manifest.json and manifest.json.sig (into m_manifest, m_sigLine): the public
    // download, else the API with the user's token (then m_apiToken and m_apiAssets say so, and
    // the binary comes the same way); done(why not), checked by checkManifest
    void fetchSignature(int ms, std::function<void(const QString &)> done);
    void apiFile(const QString &name, QDeadlineTimer deadline, std::function<void(const QByteArray &, const QString &)> done);
    QUrl publicUrl(const QString &name) const;
    // GET url; token "" sends none. Redirects are followed by hand: at most 10, each to https
    // (a test source's: to this computer only, http too); with a token only to the same scheme,
    // host and port. toFile: the body is the binary (written to the .part, hashed, counted, cut
    // at the lock's size); otherwise it is read whole (4 MiB at most). Anything but a 200 is
    // answered from its headers: its body is never read. The whole request, redirects included,
    // ends at deadline; one that sends nothing for the stall time too. done(status, body,
    // error): 404 is status 404 with no error; errors name a host, never a URL.
    // isAsset: an API asset, which GitHub redirects to its storage: that redirect is followed
    // without the token (the token goes to the API only).
    void get(const QUrl &url, const QString &token, const QByteArray &accept, bool toFile, int hops, QDeadlineTimer deadline,
             std::function<void(int, const QByteArray &, const QString &)> done, bool isAsset = false);
    QString secure(const QUrl &u) const; // "" when a redirect may go there
    static QString statusError(int status, const QString &what, const QString &repo);

    Lock m_lock;
    Source m_source;
    QString m_sourceError; // SB_RELEASE_TEST_URL refused
    QString m_dir, m_arch, m_override, m_lockPath;
    QByteArray m_manifest, m_sigLine;  // the release's, as fetched
    QString m_apiToken;                // the release came through the API with it
    QHash<QString, QUrl> m_apiAssets;  // its files there, by name
    QStringList m_seeds;
    QString m_state, m_error, m_program;
    qint64 m_received = 0, m_total = -1;
    bool m_busy = false;
    QList<std::function<void(const QString &)>> m_waiting;
    QString m_goodStat; // the stat of the copy last found to match
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QFile *m_part = nullptr;
    class QCryptographicHash *m_hash = nullptr;
    bool m_tooBig = false, m_writeFailed = false;
    bool m_sigFresh = false; // a .sig written in this run: verified once with the copy
    int m_stallMs, m_binaryMs, m_smallMs, m_optionalMs;
    int m_gen = 0; // a newer attempt makes an older one's answers stale
};
