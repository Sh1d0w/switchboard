#pragma once

#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QVariantList>
#include <QVariantMap>

// Sets up another computer for Switchboard over SSH, with the user's own SSH keys: the
// control plane on a server, or a machine for a control plane's pool. It copies
// setup-host.sh (and, for a server, the server's binaries for its CPU) and runs it there,
// turning its progress into a checklist. A sudo password is asked for only if the server
// needs one; a Tailscale or Headscale approval opens in the browser.
class HostSetup : public QObject {
    Q_OBJECT
    Q_PROPERTY(QVariantList steps READ steps NOTIFY changed)
    Q_PROPERTY(QString state READ state NOTIFY changed) // idle | running | sudo | done | failed
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString authUrl READ authUrl NOTIFY changed)
public:
    explicit HostSetup(QObject *parent = nullptr);
    ~HostSetup() override;

    QVariantList steps() const { return m_steps; }
    QString state() const { return m_state; }
    QString error() const { return m_error; }
    QString authUrl() const { return m_authUrl; }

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
    // login server: the app opens it in the browser.
    static QVariantMap parseLine(const QString &line, const QString &loginServer = {});
    // the network arguments setup-host.sh is given: "" when they can't be (they go into the
    // remote command line)
    static QStringList networkArgs(const QString &mode, const QString &network, const QString &arg);
    // where the server bundles are (linux-amd64/, linux-arm64/), "" when none
    static QString bundleRoot();
    // ssh options for every call: keys only, no prompts the app can't answer
    static QStringList sshOptions();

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
    QProcess *spawn(const QString &program, const QStringList &args);
    void forgetSecrets();
    void stopProcess();

    QString m_mode, m_target, m_serverUrl, m_machineToken, m_sudo;
    QStringList m_netArgs; // after the mode on setup-host.sh's command line
    QString m_login;       // headscale: the login server, the only other place sign-in links go
    bool m_plainOk = false;
    QString m_state = "idle", m_error, m_authUrl, m_buffer;
    QVariantList m_steps;
    QVariantMap m_result;
    QPointer<QProcess> m_proc;
};
