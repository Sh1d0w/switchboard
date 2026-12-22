#pragma once

#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QVariantList>
#include <QVariantMap>

#include "swbctl.h"

// Sets up another computer for Switchboard over SSH, with the user's own SSH keys: the
// control plane on a server, or a machine for a control plane's pool. swbctl does the work
// (`swbctl setup server|machine <target> … --yes --json --schema 1`); this reads its NDJSON
// stream (switchboard-core: docs/site/reference/setup-protocol.md) into a checklist, and answers it on stdin: a
// machine's token, a sudo password when the server needs one, "sign it from here". A Tailscale
// or Headscale approval opens in the browser (only theirs: the link is checked here too). Under
// Tailnet Lock the new computer waits to be signed: the command a signing device runs is shown,
// and swbctl signs it from this computer when it is one and the user asks.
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
    void setSwbctl(Swbctl *swbctl) { m_swbctl = swbctl; } // (default: Swbctl::shared())

    QVariantList steps() const { return m_steps; }
    QString state() const { return m_state; }
    QString error() const { return m_error; }
    QString authUrl() const { return m_authUrl; }
    QString signCommand() const { return m_signArgs.isEmpty() ? QString() : "tailscale lock sign " + m_signArgs.join(' '); }
    bool canSignHere() const { return m_canSignHere; }
    QString signPeer() const { return m_signPeer; }
    bool signing() const { return m_signing; }
    QString signError() const { return m_signError; }
    // signs the device shown as signPeer from this computer: swbctl checks again first that
    // it is still held back and still that device
    Q_INVOKABLE void signHere();

    // a control plane on target ("user@host" or an SSH config name), reached over network:
    // "tailscale", "headscale" (arg: the login server, https://…), "mesh" (arg: the
    // interface) or "local" (this computer only: an SSH tunnel). finished() then carries
    // {url, network}.
    Q_INVOKABLE void setupServer(const QString &target, const QString &network = "tailscale", const QString &arg = {});
    // target joins the pool of the control plane at serverUrl with machineToken. network:
    // "tailscale" (it's set up there) or "none" (the computer is on the server's network
    // already); plainOk: the server allows plain http to its mesh address.
    // how long a failed machine setup keeps its token for Try again (tests shorten it)
    static void setKeepTokenMs(int ms) { s_keepTokenMs = ms; }
    bool holdsToken() const { return !m_machineToken.isEmpty(); }
    Q_INVOKABLE void setupMachine(const QString &target, const QString &serverUrl, const QString &machineToken,
                                  const QString &network = "tailscale", bool plainOk = false);
    Q_INVOKABLE void giveSudoPassword(const QString &password); // when state is "sudo"
    Q_INVOKABLE void retry();
    Q_INVOKABLE void cancel(); // stops it, and back to idle from any state

    // the network as swbctl takes it ({network} or {network, arg}), "" when it can't be: checked
    // here too, for an error before anything runs
    static QStringList networkArgs(const QString &mode, const QString &network, const QString &arg);
    // a sign-in link the app may open: https://login.tailscale.com/…, or under the Headscale
    // login server given (swbctl checks it too; this is the last check before the browser)
    static bool authAllowed(const QString &url, const QString &loginServer = {});
    // the title the checklist shows for a step id, translated ("" for an id this app doesn't know)
    static QString stepTitle(const QString &id, const QString &network);

signals:
    void changed();
    void finished(const QVariantMap &result);

private:
    void begin(const QString &mode, const QString &target);
    void run();
    void onEvent(const QJsonObject &e);
    void setStep(const QString &id, const QString &state, const QString &detail = {});
    void fail(const QString &message);
    void forgetSecrets();
    void stopProcess();
    void clearSign();
    void send(const QJsonObject &line); // one NDJSON line on swbctl's stdin
    void showTools();                   // the "Getting Switchboard's tools" row, while it's at work
    Swbctl *swbctl() const;

    QString m_mode, m_target, m_serverUrl, m_machineToken;
    QStringList m_netArgs;
    QString m_login; // headscale: the login server, the only other place sign-in links go
    bool m_plainOk = false;
    QString m_state = "idle", m_error, m_authUrl, m_signError;
    QStringList m_signArgs; // nodekey:… [tlpub:…]
    QString m_signPeer;
    bool m_canSignHere = false, m_signing = false;
    QVariantList m_steps;
    QVariantMap m_result;
    QPointer<SwbctlRun> m_proc;
    QPointer<Swbctl> m_swbctl;
    int m_gen = 0;
    static inline int s_keepTokenMs = 10 * 60000;
};
