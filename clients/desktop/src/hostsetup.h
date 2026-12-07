#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QTimer>
#include <functional>
#include <QVariantList>
#include <QVariantMap>

// Sets up another computer for Switchboard over SSH, with the user's own SSH keys: the
// control plane on a server, or a machine for a control plane's pool. It copies
// setup-host.sh (and, for a server, the server's binaries for its CPU) and runs it there,
// turning its progress into a checklist. A sudo password is asked for only if the server
// needs one; a Tailscale or Headscale approval opens in the browser. Under Tailnet Lock the
// new computer waits to be signed: the command a signing device runs is shown (and run from
// this computer, when it is one and the user asks).
class HostSetup : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList steps READ steps NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed) // idle | running | sudo | done | failed
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString authUrl READ authUrl NOTIFY changed)
    // Tailnet Lock: "tailscale lock sign nodekey:… tlpub:…" while the computer waits to be signed
    Q_PROPERTY(QString signCommand READ signCommand NOTIFY changed)
    Q_PROPERTY(bool canSignHere READ canSignHere NOTIFY changed) // this computer is a signing device
    // the device the sign command is for, as this computer's Tailscale names it ("box-3
    // (100.64.0.7)"), while it sees that device held back for want of a signature; "" until then
    Q_PROPERTY(QString signPeer READ signPeer NOTIFY changed)
    Q_PROPERTY(bool signing READ signing NOTIFY changed)
    Q_PROPERTY(QString signError READ signError NOTIFY changed)
public:
    explicit HostSetup(QObject *parent = nullptr);
    ~HostSetup() override;

    QVariantList steps() const { return m_steps; }
    QString state() const { return m_state; }
    QString error() const { return m_error; }
    QString authUrl() const { return m_authUrl; }
    QString signCommand() const { return m_signArgs.isEmpty() ? QString() : "tailscale lock sign " + m_signArgs.join(' '); }
    bool canSignHere() const { return m_canSignHere; }
    QString signPeer() const { return m_signPeer; }
    bool signing() const { return m_signing; }
    QString signError() const { return m_signError; }
    // runs the sign command on this computer, for the device shown as signPeer: checked again
    // first (still held back, the same device), since the key came from the other computer
    Q_INVOKABLE void signHere();
    // from `tailscale lock status --json` (this computer's), public for tests: whether it is a
    // signing device (its own Tailnet Lock key among the trusted ones), and what it knows of
    // nodeKey: {state: "locked" (a peer held back for want of a signature), "signed" or "",
    // name: "box-3 (100.64.0.7)", its name and first address}
    static bool isSigningDevice(const QByteArray &lockStatusJson);
    static QVariantMap lockPeer(const QByteArray &lockStatusJson, const QString &nodeKey);

    // a control plane on target ("user@host" or an SSH config name), reached over network:
    // "tailscale", "headscale" (arg: the login server, https://…), "mesh" (arg: the
    // interface) or "local" (this computer only: an SSH tunnel). finished() then carries
    // {url, network}.
    Q_INVOKABLE void setupServer(const QString &target, const QString &network = "tailscale", const QString &arg = {});
    // target joins the pool of the control plane at serverUrl with machineToken. network:
    // "tailscale" (it's set up there) or "none" (the computer is on the server's network
    // already); plainOk: the server allows plain http to its mesh address.
    Q_INVOKABLE void setupMachine(const QString &target, const QString &serverUrl, const QString &machineToken,
                                  const QString &network = "tailscale", bool plainOk = false);
    Q_INVOKABLE void giveSudoPassword(const QString &password); // when state is "sudo"
    Q_INVOKABLE void retry();
    Q_INVOKABLE void cancel(); // stops it, and back to idle from any state

    // parses one progress line from setup-host.sh into (kind, fields); public for tests. A
    // sign-in link (@auth) counts only on login.tailscale.com or, given one, the Headscale
    // login server: the app opens it in the browser. @sign carries a node key and, maybe, a
    // Tailnet Lock key, both checked (they go on a command line).
    static QVariantMap parseLine(const QString &line, const QString &loginServer = {});
    // the network arguments setup-host.sh is given: "" when they can't be (they go into the
    // remote command line)
    static QStringList networkArgs(const QString &mode, const QString &network, const QString &arg);
    // where the server bundles are (linux-amd64/, linux-arm64/), "" when none
    static QString bundleRoot();

signals:
    void changed();
    void finished(const QVariantMap &result);

private:
    void begin(const QString &mode, const QString &target);
    void connectStep();
    void copyStep(const QString &arch);
    void runStep();
    void setStep(const QString &id, const QString &state, const QString &detail = {});
    void fail(const QString &message);
    QStringList sshOptions() const;
    QProcess *spawn(const QString &program, const QStringList &args);
    void forgetSecrets();
    void stopProcess();

    QString m_mode, m_target, m_serverUrl, m_machineToken, m_sudo;
    QStringList m_netArgs; // after the mode on setup-host.sh's command line
    QString m_login;       // headscale: the login server, the only other place sign-in links go
    bool m_plainOk = false;
    void clearSign();
    void queryLock();
    void runSign();
    // runs tailscale here with args, killed after timeoutMs; done(result, stdout, stderr) only
    // while the same sign request is current. result: 0 ok, 1 failed (a non-zero exit, a crash,
    // killed), 2 not installed.
    void tailscaleHere(const QStringList &args, int timeoutMs, std::function<void(int, const QByteArray &, const QByteArray &)> done);
    QString m_state = "idle", m_error, m_authUrl, m_buffer, m_signError;
    QStringList m_signArgs; // nodekey:… [tlpub:…]
    QString m_signPeer;
    bool m_canSignHere = false, m_signing = false, m_lockQuerying = false;
    int m_signGen = 0; // a new sign request (or none) makes the answers about the last one stale
    QTimer m_signPoll; // looks at this computer's lock status while a device waits
    QVariantList m_steps;
    QVariantMap m_result;
    QPointer<QProcess> m_proc;
};
