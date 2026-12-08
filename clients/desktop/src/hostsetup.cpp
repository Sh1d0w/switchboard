#include "hostsetup.h"

#include "swbctl.h"

#include <QDesktopServices>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

// The setup protocol's schema this app reads (docs/site/reference/setup-protocol.md).
static const int kSchema = 1;

HostSetup::HostSetup(QObject *parent) : QObject(parent) {}

HostSetup::~HostSetup() {
    // (swbctl stops the setup on the other computer too when it gets SIGTERM: a moment for that)
    if (m_proc) {
        QProcess *p = m_proc;
        m_proc = nullptr;
        p->terminate();
        if (!p->waitForFinished(3000))
            p->kill();
    }
}

Swbctl *HostSetup::swbctl() const { return m_swbctl ? m_swbctl.data() : Swbctl::shared(); }

bool HostSetup::authAllowed(const QString &url, const QString &loginServer) {
    static const QRegularExpression tailscale("^https://login\\.tailscale\\.com/\\S+$");
    static const QRegularExpression any("^https://\\S+$");
    if (tailscale.match(url).hasMatch())
        return true;
    return !loginServer.isEmpty() && any.match(url).hasMatch() && url.startsWith(loginServer + "/");
}

QStringList HostSetup::networkArgs(const QString &mode, const QString &network, const QString &arg) {
    static const QRegularExpression loginRe("^https://[A-Za-z0-9]([A-Za-z0-9.-]{0,251}[A-Za-z0-9])?(:[0-9]{1,5})?$");
    static const QRegularExpression ifaceRe("^[A-Za-z0-9][A-Za-z0-9_.-]{0,14}$");
    const QString a = arg.trimmed();
    if (mode == "server") {
        if ((network == "tailscale" || network == "local") && a.isEmpty())
            return {network};
        if (network == "headscale" && loginRe.match(QString(a).remove(QRegularExpression("/$"))).hasMatch())
            return {network, QString(a).remove(QRegularExpression("/$"))};
        if (network == "mesh" && ifaceRe.match(a).hasMatch())
            return {network, a};
    } else if (mode == "machine" && (network == "tailscale" || network == "none") && a.isEmpty()) {
        return {network};
    }
    return {};
}

QString HostSetup::stepTitle(const QString &id, const QString &network) {
    if (id == "tailscale")
        return network == "tailscale" ? tr("Tailscale") : network == "headscale" ? tr("Headscale") : network == "mesh" ? tr("The mesh") : tr("Network");
    if (id == "publish")
        return network == "local" ? tr("This computer only") : tr("Making it reachable");
    if (id == "install")
        return tr("Installing Switchboard");
    static const QHash<QString, const char *> titles{
        {"tools", QT_TR_NOOP("Getting Switchboard's tools")}, {"connect", QT_TR_NOOP("Connecting over SSH")},
        {"copy", QT_TR_NOOP("Copying the setup")}, {"os", QT_TR_NOOP("Checking the system")}, {"git", QT_TR_NOOP("git")},
        {"docker", QT_TR_NOOP("Docker")}, {"docker-access", QT_TR_NOOP("Docker access")},
        {"linger", QT_TR_NOOP("Staying up after logout")}, {"agent", QT_TR_NOOP("Joining your server")},
        {"tailscale-autoupdate", QT_TR_NOOP("Keeping Tailscale up to date")}, {"start", QT_TR_NOOP("Starting it")},
        {"check", QT_TR_NOOP("Checking this computer")}};
    const auto it = titles.constFind(id);
    return it == titles.constEnd() ? QString() : tr(it.value());
}

void HostSetup::setupServer(const QString &target, const QString &network, const QString &arg) {
    m_netArgs = networkArgs("server", network, arg);
    m_login = network == "headscale" && !m_netArgs.isEmpty() ? m_netArgs.value(1) : QString();
    begin("server", target);
}

void HostSetup::setupMachine(const QString &target, const QString &serverUrl, const QString &machineToken, const QString &network, bool plainOk) {
    m_serverUrl = serverUrl;
    m_machineToken = machineToken;
    m_plainOk = plainOk;
    m_netArgs = networkArgs("machine", network, {});
    m_login.clear();
    begin("machine", target);
}

void HostSetup::begin(const QString &mode, const QString &target) {
    stopProcess();
    const int gen = ++m_gen;
    m_mode = mode;
    m_target = target.trimmed();
    m_error.clear();
    m_authUrl.clear();
    clearSign();
    m_result.clear();
    m_ended = false;
    // The rows swbctl's plan will name (it replaces them, by id, as soon as it starts).
    const QString net = m_netArgs.value(0);
    QStringList ids{"connect", "copy", "os", "git", "docker", "docker-access", "tailscale", "linger"};
    ids += mode == "server" ? QStringList{"install", "publish"} : QStringList{"agent"};
    // Tailscale's auto-update is turned on last, wherever Tailscale runs on that computer
    if (net == "tailscale" || net == "headscale" || (mode == "machine" && net == "none"))
        ids << "tailscale-autoupdate";
    m_steps.clear();
    for (const QString &id : ids)
        m_steps.append(QVariantMap{{"id", id}, {"title", stepTitle(id, net)}, {"state", "wait"}, {"detail", ""}});
    static const QRegularExpression targetRe("^[A-Za-z0-9._@-]+$"); // never an option or shell text
    if (m_target.isEmpty() || !targetRe.match(m_target).hasMatch() || m_target.startsWith('-'))
        return fail(tr("Enter the server's SSH address, like user@host or a name from your SSH config."));
    if (m_netArgs.isEmpty())
        return fail(net.isEmpty() && mode == "server" ? tr("Check the network's details: a Headscale server like https://headscale.example.com, or an interface name like wg0.")
                                                      : tr("Unknown network."));
    m_state = "running";
    emit changed();
    Swbctl *sw = swbctl();
    connect(sw, &Swbctl::changed, this, &HostSetup::showTools, Qt::UniqueConnection);
    sw->ensure([this, gen](const QString &err) {
        if (gen != m_gen)
            return;
        if (!err.isEmpty()) {
            setStep("tools", "fail");
            return fail(err);
        }
        setStep("tools", "ok");
        run();
    });
}

void HostSetup::showTools() {
    Swbctl *sw = swbctl();
    if (m_state != "running" || m_proc)
        return;
    const QString st = sw->state();
    bool have = false;
    for (const auto &s : std::as_const(m_steps))
        have = have || s.toMap().value("id") == "tools";
    if (!have && st != "downloading")
        return;
    if (!have)
        m_steps.prepend(QVariantMap{{"id", "tools"}, {"title", stepTitle("tools", {})}, {"state", "run"}, {"detail", ""}});
    if (st == "downloading" && sw->total() > 0)
        setStep("tools", "run", tr("%1 of %2 MB").arg(sw->received() / 1048576.0, 0, 'f', 1).arg(sw->total() / 1048576.0, 0, 'f', 1));
    else
        emit changed();
}

void HostSetup::run() {
    QStringList args{"setup", m_mode, m_target, "--network", m_netArgs.value(0)};
    if (m_netArgs.value(0) == "headscale")
        args << "--login-server" << m_netArgs.value(1);
    else if (m_netArgs.value(0) == "mesh")
        args << "--iface" << m_netArgs.value(1);
    args << "--yes" << "--json" << "--schema" << QString::number(kSchema);
    auto *p = new QProcess(this);
    p->setProgram(swbctl()->program());
    p->setArguments(args);
    m_proc = p;
    m_buffer.clear();
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        if (m_proc != p) // (stopped: what it still says is for nobody)
            return;
        m_buffer += p->readAllStandardOutput();
        qsizetype nl;
        while (m_proc == p && (nl = m_buffer.indexOf('\n')) >= 0) {
            const QByteArray line = m_buffer.left(nl);
            m_buffer.remove(0, nl + 1);
            onLine(line);
        }
    });
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus) {
        p->deleteLater();
        if (m_proc != p)
            return;
        m_buffer += p->readAllStandardOutput();
        for (qsizetype nl; m_proc == p && (nl = m_buffer.indexOf('\n')) >= 0;) {
            const QByteArray line = m_buffer.left(nl);
            m_buffer.remove(0, nl + 1);
            onLine(line);
        }
        if (m_proc != p)
            return;
        m_proc = nullptr;
        if (!m_ended) // (it ended without saying how)
            fail(tr("The setup stopped (swbctl exited with %1): %2").arg(code).arg(QString::fromUtf8(p->readAllStandardError()).trimmed().right(300)));
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || m_proc != p)
            return;
        m_proc = nullptr;
        p->deleteLater();
        fail(tr("Couldn't run swbctl (%1): %2").arg(p->program(), p->errorString()));
    });
    p->start();
    // a machine's server and token: the first line on stdin, never in arguments or files.
    // stdin stays open (its end would answer every later question "none").
    if (m_mode == "machine")
        send(QJsonObject{{"type", "secrets"}, {"machine_token", m_machineToken}, {"server_url", m_serverUrl}, {"plain_ok", m_plainOk}});
}

void HostSetup::send(const QJsonObject &line) {
    if (!m_proc)
        return;
    QByteArray b = QJsonDocument(line).toJson(QJsonDocument::Compact) + "\n";
    m_proc->write(b);
    b.fill('\0'); // (a secret's copy here goes; QProcess keeps its own until written)
}

void HostSetup::onLine(const QByteArray &raw) {
    const QByteArray line = raw.trimmed();
    if (line.isEmpty())
        return;
    const QJsonObject e = QJsonDocument::fromJson(line).object();
    const QString type = e.value("type").toString();
    if (type == "hello") {
        const int schema = e.value("schema").toInt();
        if (schema != kSchema) {
            m_ended = true;
            stopProcess();
            return fail(tr("This swbctl speaks setup protocol %1; this app needs %2.").arg(schema).arg(kSchema));
        }
    } else if (type == "plan") {
        QVariantList steps;
        for (const auto &s : std::as_const(m_steps)) // (the tools row stays first)
            if (s.toMap().value("id") == "tools")
                steps << s;
        for (const auto &v : e.value("steps").toArray()) {
            const QJsonObject s = v.toObject();
            const QString id = s.value("id").toString();
            QString title = stepTitle(id, id == "tailscale" ? s.value("network").toString() : m_netArgs.value(0));
            if (title.isEmpty())
                title = s.value("title").toString(id);
            steps << QVariantMap{{"id", id}, {"title", title}, {"state", "wait"}, {"detail", ""}};
        }
        m_steps = steps;
        emit changed();
    } else if (type == "step") {
        QString detail = e.value("text").toString();
        QStringList warnings;
        for (const auto &w : e.value("warnings").toArray())
            warnings << w.toString();
        if (!warnings.isEmpty()) // (things to add later: shown under the step)
            detail = (detail.isEmpty() ? warnings : QStringList{detail} + warnings).join("\n");
        const QString id = e.value("id").toString(), state = e.value("state").toString();
        static const QStringList states{"run", "ok", "skip", "fail"};
        if (!states.contains(state))
            return;
        if (m_state == "sudo") // (it goes on: the password was given)
            m_state = "running";
        setStep(id, state, detail);
        if (id == "tailscale" && state != "run")
            clearSign(); // (signed, or given up)
    } else if (type == "need") {
        if (e.value("what").toString() == "sudo") {
            for (auto &s : m_steps)
                if (s.toMap().value("state") == "run") {
                    QVariantMap m = s.toMap();
                    m["state"] = "wait";
                    s = m;
                }
            m_state = "sudo";
            emit changed();
        }
        // ("sign" is optional: the sign card offers it; anything else is a flag the app passes)
    } else if (type == "auth") {
        const QString url = e.value("url").toString();
        if (url.isEmpty()) {
            m_authUrl.clear();
        } else if (authAllowed(url, m_login)) {
            m_authUrl = url;
            QDesktopServices::openUrl(QUrl(m_authUrl));
        }
        emit changed();
    } else if (type == "sign") {
        static const QRegularExpression nodeRe("^nodekey:[0-9a-f]{64}$"), tlRe("^tlpub:[0-9a-f]{64}$");
        const QString nk = e.value("nodekey").toString(), tl = e.value("tlpub").toString();
        if (nk.isEmpty())
            return clearSign();
        if (!nodeRe.match(nk).hasMatch() || (!tl.isEmpty() && !tlRe.match(tl).hasMatch()))
            return; // (it goes on a command line the user may copy: only what it must be)
        QStringList args{nk};
        if (!tl.isEmpty())
            args << tl;
        if (args != m_signArgs) {
            m_authUrl.clear(); // (signed in: what's left is the signature)
            m_signArgs = args;
        }
        m_signPeer = e.value("peer").toString();
        m_canSignHere = e.value("can_sign_here").toBool();
        m_signing = e.value("signing").toBool();
        m_signError = e.value("error").toString();
        emit changed();
    } else if (type == "progress") {
        if (e.value("id").toString() == "download") {
            const double done = e.value("done").toDouble(), total = e.value("total").toDouble();
            if (total > 0)
                setStep("copy", "run", tr("Downloading swbctl for its CPU: %1 of %2 MB").arg(done / 1048576.0, 0, 'f', 1).arg(total / 1048576.0, 0, 'f', 1));
        }
    } else if (type == "result") {
        m_result = e.toVariantMap();
        m_result.remove("type");
    } else if (type == "done") {
        m_ended = true;
        forgetSecrets();
        clearSign();
        m_authUrl.clear();
        m_state = "done";
        emit changed();
        emit finished(m_result);
    } else if (type == "error") {
        m_ended = true;
        m_authUrl.clear();
        clearSign();
        if (m_state == "idle") // (cancelled here: it only says where it stopped)
            return;
        QString message = e.value("message").toString();
        if (message.isEmpty())
            message = tr("The setup stopped.");
        fail(message);
    }
}

void HostSetup::giveSudoPassword(const QString &password) {
    if (m_state != "sudo" || !m_proc)
        return;
    send(QJsonObject{{"type", "sudo"}, {"password", password}});
    m_state = "running";
    emit changed();
}

void HostSetup::signHere() {
    if (m_signArgs.isEmpty() || !m_canSignHere || m_signPeer.isEmpty() || m_signing || !m_proc)
        return;
    m_signing = true; // (swbctl's next sign event says how it went)
    m_signError.clear();
    emit changed();
    send(QJsonObject{{"type", "sign"}});
}

void HostSetup::retry() {
    if (m_state == "failed")
        begin(m_mode, m_target);
}

void HostSetup::forgetSecrets() { m_machineToken.clear(); }

void HostSetup::stopProcess() {
    ++m_gen;
    if (!m_proc)
        return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    // SIGTERM: swbctl stops the setup there too and says where it stopped; killed if it lingers
    p->closeWriteChannel();
    p->terminate();
    QTimer::singleShot(10000, p, [p] { p->kill(); });
}

void HostSetup::cancel() {
    stopProcess();
    clearSign();
    forgetSecrets();
    m_authUrl.clear();
    if (m_state != "idle") {
        m_state = "idle";
        emit changed();
    }
}

void HostSetup::clearSign() {
    m_signArgs.clear();
    m_signPeer.clear();
    m_canSignHere = m_signing = false;
    m_signError.clear();
    emit changed();
}

void HostSetup::setStep(const QString &id, const QString &state, const QString &detail) {
    for (auto &s : m_steps) {
        QVariantMap m = s.toMap();
        if (m.value("id") == id) {
            m["state"] = state;
            if (!detail.isEmpty())
                m["detail"] = detail.trimmed();
            s = m;
        }
    }
    emit changed();
}

void HostSetup::fail(const QString &message) {
    for (auto &s : m_steps) {
        QVariantMap m = s.toMap();
        if (m.value("state") == "run") {
            m["state"] = "fail";
            s = m;
        }
    }
    // (the machine token stays for Try again)
    m_error = message;
    m_state = "failed";
    emit changed();
}
