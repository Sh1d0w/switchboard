#include "hostsetup.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUrl>

static const char *kRemoteDir = ".cache/switchboard-setup";

HostSetup::HostSetup(QObject *parent) : QObject(parent) {}

HostSetup::~HostSetup() { cancel(); }

QString HostSetup::bundleRoot() {
    const QString app = QCoreApplication::applicationDirPath();
    for (const QString &dir : {qEnvironmentVariable("SB_SERVER_BUNDLES"), app + "/../lib/switchboard/server", app + "/../../../dist/server"}) {
        if (!dir.isEmpty() && QFileInfo::exists(dir + "/linux-amd64/setup-host.sh"))
            return QDir(dir).absolutePath();
    }
    return {};
}

QVariantMap HostSetup::parseLine(const QString &line, const QString &loginServer) {
    // @step <id> <state> <text>   @auth <url>   @result <key>=<value>
    static const QRegularExpression stepRe("^@step (\\S+) (run|ok|skip|fail) ?(.*)$");
    static const QRegularExpression authRe("^@auth (https://login\\.tailscale\\.com/\\S+)$");
    static const QRegularExpression anyAuthRe("^@auth (https://\\S+)$");
    if (auto m = anyAuthRe.match(line); m.hasMatch() && !loginServer.isEmpty() && m.captured(1).startsWith(loginServer + "/"))
        return {{"kind", "auth"}, {"url", m.captured(1)}};
    static const QRegularExpression resultRe("^@result ([a-z]+)=(\\S*)$");
    static const QRegularExpression signRe("^@sign (nodekey:[0-9a-f]{64})(?: (tlpub:[0-9a-f]{64}))?$");
    if (auto m = signRe.match(line); m.hasMatch())
        return {{"kind", "sign"}, {"nodekey", m.captured(1)}, {"tlpub", m.captured(2)}};
    if (auto m = stepRe.match(line); m.hasMatch())
        return {{"kind", "step"}, {"id", m.captured(1)}, {"state", m.captured(2)}, {"text", m.captured(3)}};
    if (auto m = authRe.match(line); m.hasMatch())
        return {{"kind", "auth"}, {"url", m.captured(1)}};
    if (auto m = resultRe.match(line); m.hasMatch())
        return {{"kind", "result"}, {"key", m.captured(1)}, {"value", m.captured(2)}};
    return {};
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
    m_mode = mode;
    m_target = target.trimmed();
    m_sudo.clear();
    m_error.clear();
    m_authUrl.clear();
    clearSign();
    m_result.clear();
    // One row per step, in order; setup-host.sh reports the ones after "copy".
    // (the network row's id is "tailscale" whatever the network: the script's step id)
    const QString net = m_netArgs.value(0);
    const QString netTitle = net == "tailscale" ? tr("Tailscale") : net == "headscale" ? tr("Headscale") : net == "mesh" ? tr("The mesh") : tr("Network");
    QList<QPair<QString, QString>> rows = {
        {"connect", tr("Connecting over SSH")}, {"copy", tr("Copying the setup")}, {"os", tr("Checking the system")},
        {"git", tr("git")}, {"docker", tr("Docker")}, {"docker-access", tr("Docker access")},
        {"tailscale", netTitle}, {"linger", tr("Staying up after logout")}};
    if (mode == "server")
        rows += {{"install", tr("Installing Switchboard")}, {"publish", net == "local" ? tr("This computer only") : tr("Making it reachable")}};
    else
        rows += {{"agent", tr("Installing the machine agent")}};
    m_steps.clear();
    for (const auto &r : rows)
        m_steps.append(QVariantMap{{"id", r.first}, {"title", r.second}, {"state", "wait"}, {"detail", ""}});
    static const QRegularExpression targetRe("^[A-Za-z0-9._@-]+$"); // never an option or shell text
    if (m_target.isEmpty() || !targetRe.match(m_target).hasMatch() || m_target.startsWith('-'))
        return fail(tr("Enter the server's SSH address, like user@host or a name from your SSH config."));
    if (m_netArgs.isEmpty())
        return fail(net.isEmpty() && mode == "server" ? tr("Check the network's details: a Headscale server like https://headscale.example.com, or an interface name like wg0.")
                                                      : tr("Unknown network."));
    if (bundleRoot().isEmpty())
        return fail(tr("This app was built without the server bundle (make server-bundle, or install the package)."));
    m_state = "running";
    emit changed();
    connectStep();
}

QStringList HostSetup::sshOptions() const {
    // keys only (the agent may ask to approve), no prompts the app can't answer; a host seen
    // for the first time is remembered
    return {"-o", "BatchMode=yes", "-o", "ConnectTimeout=15", "-o", "StrictHostKeyChecking=accept-new", "-o", "ServerAliveInterval=15"};
}

QProcess *HostSetup::spawn(const QString &program, const QStringList &args) {
    auto *p = new QProcess(this);
    p->setProgram(program);
    p->setArguments(args);
    m_proc = p;
    // finished() never comes for a program that can't start (no ssh installed, say)
    connect(p, &QProcess::errorOccurred, this, [this, p, program](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart || m_proc != p)
            return;
        p->deleteLater();
        m_proc = nullptr;
        fail(tr("Couldn't run %1: is OpenSSH installed?").arg(program));
    });
    return p;
}

void HostSetup::forgetSecrets() {
    m_sudo.clear();
    m_machineToken.clear();
}

void HostSetup::connectStep() {
    setStep("connect", "run");
    auto *p = spawn("ssh", sshOptions() << m_target << QString("uname -m && mkdir -p %1 && chmod 700 %1").arg(kRemoteDir));
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        if (m_proc != p)
            return;
        const QString out = QString::fromUtf8(p->readAllStandardOutput()).trimmed();
        if (code != 0) {
            const QString err = QString::fromUtf8(p->readAllStandardError()).trimmed().split('\n').last();
            return fail(tr("Couldn't connect to %1: %2").arg(m_target, err.isEmpty() ? tr("ssh failed") : err));
        }
        // the last line: a login banner may come first
        const QString machine = out.split('\n').last().trimmed();
        if (machine != "x86_64" && machine != "aarch64")
            return fail(tr("%1 has a processor Switchboard doesn't support (%2).").arg(m_target, machine));
        const QString arch = machine == "aarch64" ? "arm64" : "amd64";
        setStep("connect", "ok", m_target);
        copyStep(arch);
    });
    p->start();
}

void HostSetup::copyStep(const QString &arch) {
    setStep("copy", "run");
    const QString dir = bundleRoot() + "/linux-" + arch;
    QStringList files{dir + "/setup-host.sh"};
    if (m_mode == "server") // (the server also checks a mesh interface before it's installed)
        files << dir + "/switchboardd" << dir + "/swbctl";
    for (const QString &f : files)
        if (!QFileInfo::exists(f))
            return fail(tr("The server bundle for %1 is missing (%2).").arg(arch, f));
    auto *p = spawn("scp", QStringList{"-q"} + sshOptions() + files + QStringList{m_target + ":" + kRemoteDir + "/"});
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        if (m_proc != p)
            return;
        if (code != 0)
            return fail(tr("Couldn't copy the setup: %1").arg(QString::fromUtf8(p->readAllStandardError()).trimmed()));
        setStep("copy", "ok");
        runStep();
    });
    p->start();
}

void HostSetup::runStep() {
    m_buffer.clear();
    // (each argument passed networkArgs: no shell text can get in)
    const QString cmd = QString("sh %1/setup-host.sh %2 %3").arg(kRemoteDir, m_mode, m_netArgs.join(' '));
    auto *p = spawn("ssh", sshOptions() << m_target << cmd);
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        m_buffer += QString::fromUtf8(p->readAllStandardOutput());
        int nl;
        while ((nl = m_buffer.indexOf('\n')) >= 0) {
            const QVariantMap l = parseLine(m_buffer.left(nl).trimmed(), m_login);
            m_buffer.remove(0, nl + 1);
            const QString kind = l.value("kind").toString();
            if (kind == "step") {
                setStep(l.value("id").toString(), l.value("state").toString(), l.value("text").toString());
                if (l.value("id") == "tailscale" && l.value("state") != "run")
                    clearSign(); // (signed, or given up)
            } else if (kind == "sign") {
                m_authUrl.clear(); // (signed in: what's left is the signature)
                m_signArgs = QStringList{l.value("nodekey").toString()};
                if (!l.value("tlpub").toString().isEmpty())
                    m_signArgs << l.value("tlpub").toString();
                emit changed();
                // is this computer one of the signing devices? (then it can sign from here)
                auto *q = new QProcess(this);
                connect(q, &QProcess::finished, this, [this, q](int code) {
                    q->deleteLater();
                    m_canSignHere = code == 0 && !m_signArgs.isEmpty() && isSigningDevice(q->readAllStandardOutput());
                    emit changed();
                });
                connect(q, &QProcess::errorOccurred, q, &QObject::deleteLater); // (no tailscale here)
                q->start("tailscale", {"lock", "status", "--json"});
            } else if (kind == "auth") {
                m_authUrl = l.value("url").toString();
                QDesktopServices::openUrl(QUrl(m_authUrl));
                emit changed();
            } else if (kind == "result") {
                m_result.insert(l.value("key").toString(), l.value("value").toString());
            }
        }
    });
    connect(p, &QProcess::finished, this, [this, p](int code) {
        p->deleteLater();
        if (m_proc != p)
            return;
        m_authUrl.clear();
        clearSign();
        if (code == 10) { // it needs the sudo password
            for (auto &s : m_steps)
                if (s.toMap().value("state") == "run") {
                    QVariantMap m = s.toMap();
                    m["state"] = "wait";
                    s = m;
                }
            m_state = "sudo";
            emit changed();
            return;
        }
        if (code != 0) {
            QString why;
            for (const auto &s : m_steps)
                if (s.toMap().value("state") == "fail")
                    why = s.toMap().value("detail").toString();
            return fail(why.isEmpty() ? tr("The setup stopped: %1").arg(QString::fromUtf8(p->readAllStandardError()).trimmed().right(300)) : why);
        }
        forgetSecrets();
        m_state = "done";
        emit changed();
        emit finished(m_result);
    });
    p->start();
    // what the script reads first: the sudo password (maybe none), then a machine's server
    // and token. Through stdin: never in arguments or files.
    QByteArray in = m_sudo.toUtf8() + "\n";
    if (m_mode == "machine")
        in += m_serverUrl.toUtf8() + "\n" + m_machineToken.toUtf8() + "\n" + (m_plainOk ? "1" : "") + "\n";
    p->write(in);
    p->closeWriteChannel();
}

void HostSetup::giveSudoPassword(const QString &password) {
    if (m_state != "sudo")
        return;
    m_sudo = password;
    m_state = "running";
    emit changed();
    runStep(); // the copied files are still there
}

void HostSetup::retry() {
    if (m_state == "failed")
        begin(m_mode, m_target);
}

void HostSetup::stopProcess() {
    if (m_proc) {
        QProcess *p = m_proc;
        m_proc = nullptr;
        p->kill();
        p->waitForFinished(1000);
    }
}

void HostSetup::cancel() {
    stopProcess();
    forgetSecrets();
    if (m_state != "idle") {
        m_state = "idle";
        emit changed();
    }
}

bool HostSetup::isSigningDevice(const QByteArray &lockStatusJson) {
    const QJsonObject st = QJsonDocument::fromJson(lockStatusJson).object();
    const QString mine = st.value("PublicKey").toString();
    if (!st.value("Enabled").toBool() || mine.isEmpty())
        return false;
    for (const auto &k : st.value("TrustedKeys").toArray())
        if (k.toObject().value("Public").toString() == mine)
            return true;
    return false;
}

QString HostSetup::peerLockState(const QByteArray &lockStatusJson, const QString &nodeKey) {
    const QJsonObject st = QJsonDocument::fromJson(lockStatusJson).object();
    const auto has = [&](const char *list) {
        for (const auto &p : st.value(list).toArray())
            if (p.toObject().value("NodeKey").toString() == nodeKey)
                return true;
        return false;
    };
    return nodeKey.isEmpty() ? QString() : has("FilteredPeers") ? "locked" : has("VisiblePeers") ? "signed" : QString();
}

void HostSetup::clearSign() {
    m_signArgs.clear();
    m_canSignHere = m_signing = false;
    m_signError.clear();
    emit changed();
}

void HostSetup::signHere() {
    if (m_signArgs.isEmpty() || m_signing)
        return;
    m_signing = true;
    m_signError.clear();
    emit changed();
    // first: is it a device this tailnet holds back? (the key came from the other computer)
    auto *check = new QProcess(this);
    const QStringList args = m_signArgs;
    connect(check, &QProcess::finished, this, [this, check, args](int code) {
        check->deleteLater();
        if (m_signArgs != args) // (moved on meanwhile)
            return;
        const QString st = code == 0 ? peerLockState(check->readAllStandardOutput(), args.value(0)) : QString();
        if (st == "locked")
            return runSign();
        m_signing = false;
        if (st != "signed") // (signed: the setup notices by itself)
            m_signError = tr("This computer doesn't see %1 waiting to be signed yet. Try again in a moment.").arg(m_target);
        emit changed();
    });
    connect(check, &QProcess::errorOccurred, this, [this, check](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        check->deleteLater();
        m_signing = false;
        m_signError = tr("Tailscale's command isn't installed on this computer.");
        emit changed();
    });
    check->start("tailscale", {"lock", "status", "--json"});
}

void HostSetup::runSign() {
    auto *q = new QProcess(this);
    q->setProcessChannelMode(QProcess::MergedChannels);
    connect(q, &QProcess::finished, this, [this, q](int code) {
        q->deleteLater();
        m_signing = false;
        if (code != 0) { // (signed, the script notices and goes on by itself)
            const QString out = QString::fromUtf8(q->readAll()).trimmed();
            m_signError = out.contains("access denied", Qt::CaseInsensitive) || out.contains("permission", Qt::CaseInsensitive)
                              ? tr("This computer's Tailscale needs administrator rights to sign: run the command in a terminal with sudo.")
                              : (out.isEmpty() ? tr("Signing failed.") : out.left(300));
        }
        emit changed();
    });
    connect(q, &QProcess::errorOccurred, this, [this, q](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart)
            return;
        q->deleteLater();
        m_signing = false;
        m_signError = tr("Tailscale's command isn't installed on this computer.");
        emit changed();
    });
    q->start("tailscale", QStringList{"lock", "sign"} + m_signArgs);
}

void HostSetup::setStep(const QString &id, const QString &state, const QString &detail) {
    for (auto &s : m_steps) {
        QVariantMap m = s.toMap();
        if (m.value("id") == id) {
            m["state"] = state;
            if (!detail.isEmpty())
                m["detail"] = detail;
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
    m_sudo.clear(); // asked for again; the machine token stays for Try again
    m_error = message;
    m_state = "failed";
    emit changed();
}
