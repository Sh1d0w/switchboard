#pragma once

#include <QHostAddress>
#include <QList>
#include <QRegularExpression>
#include <QString>
#include <QUrl>

// The client address rules (client contract, "Choosing the server"). Whoever reaches the
// server controls it, and the app sends it everything, so plain http goes only where it can't
// be read on the way: this computer, or a mesh (private, CGNAT or unique-local addresses,
// which WireGuard and the like encrypt). Never in the clear to a public address.
namespace ServerAddress {

// mesh: plain http to this address is fine (loopback, private incl. unique-local fc00::/7,
// CGNAT 100.64.0.0/10)
inline bool meshIp(const QHostAddress &a) {
    if (a.isNull())
        return false;
    bool v4 = false;
    const QHostAddress ip = a.protocol() == QAbstractSocket::IPv6Protocol ? QHostAddress(a.toIPv4Address(&v4)) : a;
    const QHostAddress x = v4 ? ip : a;
    return x.isLoopback() || x.isPrivateUse() || x.isInSubnet(QHostAddress("100.64.0.0"), 10);
}

// all the addresses a name resolved to are on the mesh (and there is at least one)
inline bool allMesh(const QList<QHostAddress> &addrs) {
    if (addrs.isEmpty())
        return false;
    for (const QHostAddress &a : addrs)
        if (!meshIp(a))
            return false;
    return true;
}

// an IP address or localhost, as typed in a URL (brackets removed)
inline bool literal(const QString &host) { return host == "localhost" || !QHostAddress(host).isNull(); }

// normalize: trimmed, trailing slashes removed, a scheme added when none was typed (https for
// a dotted name, http for an IP address, localhost or a name with no dot), "" when it can't be
// a server's address.
inline QString normalize(const QString &raw) {
    QString url = raw.trimmed().remove(QRegularExpression("/+$"));
    if (url.isEmpty())
        return {};
    if (!url.contains("://")) {
        QString host = url.section('/', 0, 0);
        if (host.startsWith('['))
            host = host.section(']', 0, 0).mid(1);
        else if (host.count(':') == 1)
            host = host.section(':', 0, 0);
        url = (literal(host) || !host.contains('.') ? "http://" : "https://") + url;
    }
    const QUrl u(url);
    if (!u.isValid() || (u.scheme() != "http" && u.scheme() != "https") || u.host().isEmpty() || !u.path().isEmpty() ||
        !u.userInfo().isEmpty() || u.hasQuery() || u.hasFragment())
        return {};
    return url;
}

enum class Plain { Fine, Resolve, Refused };

// whether the address may be used as it is: https, or http to this computer or a mesh IP
// (Fine); http to a name (Resolve: fine only when every address it resolves to is a mesh
// one); http to a public IP (Refused).
inline Plain check(const QUrl &u) {
    if (u.scheme() == "https" || u.host() == "localhost")
        return Plain::Fine;
    const QHostAddress a(u.host());
    if (!a.isNull())
        return meshIp(a) ? Plain::Fine : Plain::Refused;
    return Plain::Resolve;
}

} // namespace ServerAddress
