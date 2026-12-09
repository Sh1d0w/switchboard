#pragma once

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QMutex>
#include <QUrl>
#include <QtEndian>
#include <QHostAddress>
#include <QNetworkInterface>
#include <QString>
#include <functional>

#ifdef Q_OS_LINUX
#include <cstring>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <net/if.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

// Plain http to the server leaves this computer only through a mesh (VPN) interface: the
// kernel's route to the address must go out of a WireGuard or tun/tap device that isn't
// hardware, a bridge or a bridge port, has no public address and routes no internet addresses
// in any table (no default route: a full-tunnel VPN would carry it to its provider). While the
// mesh is down, or when a LAN uses the same range, nothing is sent: whoever answered for that
// address would read everything. (The server's mesh listeners apply the same test,
// switchboard-core: internal/listen/check.go.)
namespace MeshRoute {

// private (incl. unique-local) or CGNAT: where a mesh's addresses live
inline bool meshAddr(const QHostAddress &a) {
    return a.isPrivateUse() || a.isInSubnet(QHostAddress("100.64.0.0"), 10);
}

inline QHostAddress unmapped(const QHostAddress &a) {
    bool v4 = false;
    const quint32 x = a.toIPv4Address(&v4);
    return v4 && a.protocol() == QAbstractSocket::IPv6Protocol ? QHostAddress(x) : a;
}

// a route's destination lies wholly in a mesh range (or is link-local or multicast)
inline bool meshRoute(const QHostAddress &dst, int len) {
    if (dst.isLinkLocal() || dst.isMulticast())
        return true;
    const QList<QPair<QHostAddress, int>> ranges = {{QHostAddress("10.0.0.0"), 8}, {QHostAddress("172.16.0.0"), 12}, {QHostAddress("192.168.0.0"), 16},
                                                    {QHostAddress("100.64.0.0"), 10}, {QHostAddress("fc00::"), 7}};
    for (const auto &r : ranges)
        if (r.first.protocol() == dst.protocol() && r.second <= len && dst.isInSubnet(r.first, r.second))
            return true;
    return false;
}

#ifdef Q_OS_LINUX
// one netlink request; each answer message goes to each() until it returns false or the dump ends
inline QString rtnl(QByteArray req, const std::function<bool(nlmsghdr *)> &each) {
    const int fd = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC, NETLINK_ROUTE);
    if (fd < 0)
        return QStringLiteral("can't read the routes");
    sockaddr_nl sa{};
    sa.nl_family = AF_NETLINK;
    QString err;
    if (sendto(fd, req.constData(), req.size(), 0, reinterpret_cast<sockaddr *>(&sa), sizeof sa) < 0) {
        close(fd);
        return QStringLiteral("can't read the routes");
    }
    QByteArray buf(65536, 0);
    for (bool more = true; more;) {
        int n = int(recv(fd, buf.data(), buf.size(), 0));
        if (n <= 0) {
            err = QStringLiteral("can't read the routes");
            break;
        }
        for (auto *h = reinterpret_cast<nlmsghdr *>(buf.data()); NLMSG_OK(h, n); h = NLMSG_NEXT(h, n)) {
            if (h->nlmsg_type == NLMSG_DONE) {
                more = false;
                break;
            }
            if (h->nlmsg_type == NLMSG_ERROR) {
                const auto *e = static_cast<nlmsgerr *>(NLMSG_DATA(h));
                if (e->error != 0)
                    err = QStringLiteral("no route");
                more = false;
                break;
            }
            if (!each(h)) {
                more = false;
                break;
            }
        }
        if (!(reinterpret_cast<nlmsghdr *>(req.data())->nlmsg_flags & NLM_F_DUMP))
            more = false;
    }
    close(fd);
    return err;
}

inline QByteArray rtmRequest(int flags, int family, const QHostAddress &dst = {}) {
    QByteArray addr;
    if (!dst.isNull()) {
        if (family == AF_INET) {
            const quint32 v = qToBigEndian(dst.toIPv4Address());
            addr = QByteArray(reinterpret_cast<const char *>(&v), 4);
        } else {
            const Q_IPV6ADDR v = dst.toIPv6Address();
            addr = QByteArray(reinterpret_cast<const char *>(v.c), 16);
        }
    }
    const int alen = addr.isEmpty() ? 0 : RTA_LENGTH(addr.size());
    QByteArray b(NLMSG_LENGTH(sizeof(rtmsg)) + RTA_ALIGN(alen), 0);
    auto *h = reinterpret_cast<nlmsghdr *>(b.data());
    h->nlmsg_len = b.size();
    h->nlmsg_type = RTM_GETROUTE;
    h->nlmsg_flags = NLM_F_REQUEST | flags;
    h->nlmsg_seq = 1;
    auto *rt = static_cast<rtmsg *>(NLMSG_DATA(h));
    rt->rtm_family = family;
    if (!addr.isEmpty()) {
        rt->rtm_dst_len = addr.size() * 8;
        auto *a = reinterpret_cast<rtattr *>(b.data() + NLMSG_LENGTH(sizeof(rtmsg)));
        a->rta_len = alen;
        a->rta_type = RTA_DST;
        memcpy(RTA_DATA(a), addr.constData(), addr.size());
    }
    return b;
}

// which interface the kernel sends to ip through (policy rules and every table apply), 0: none
inline int routeOif(const QHostAddress &ip) {
    int oif = 0;
    const int fam = ip.protocol() == QAbstractSocket::IPv4Protocol ? AF_INET : AF_INET6;
    rtnl(rtmRequest(0, fam, ip), [&](nlmsghdr *h) {
        if (h->nlmsg_type != RTM_NEWROUTE)
            return true;
        auto *rt = static_cast<rtmsg *>(NLMSG_DATA(h));
        if (rt->rtm_type != RTN_UNICAST)
            return false;
        int len = RTM_PAYLOAD(h);
        for (auto *a = RTM_RTA(rt); RTA_OK(a, len); a = RTA_NEXT(a, len))
            if (a->rta_type == RTA_OIF)
                oif = *static_cast<int *>(RTA_DATA(a));
        return false;
    });
    return oif;
}

// "" when the interface can carry nothing but a mesh; otherwise why not
inline QString meshDevice(int idx) {
    char name[IF_NAMESIZE + 1] = {};
    if (idx <= 0 || !if_indextoname(idx, name))
        return QStringLiteral("there's no route to it");
    const QString n = QString::fromLocal8Bit(name), d = "/sys/class/net/" + n;
    if (QFile::exists(d + "/device") || QFile::exists(d + "/bridge") || QFile::exists(d + "/brport"))
        return QStringLiteral("the route goes through %1, a LAN interface, not a mesh").arg(n);
    QFile ue(d + "/uevent");
    const bool wireguard = ue.open(QIODevice::ReadOnly) && ue.readAll().contains("DEVTYPE=wireguard\n");
    if (!wireguard && !QFile::exists(d + "/tun_flags"))
        return QStringLiteral("the route goes through %1, which isn't a mesh (VPN) interface").arg(n);
    for (const QNetworkAddressEntry &e : QNetworkInterface::interfaceFromIndex(idx).addressEntries()) {
        const QHostAddress a = unmapped(e.ip());
        if (!a.isLinkLocal() && !meshAddr(a))
            return QStringLiteral("%1 has a public address").arg(n);
    }
    QString why;
    const QString err = rtnl(rtmRequest(NLM_F_DUMP, AF_UNSPEC), [&](nlmsghdr *h) {
        if (h->nlmsg_type != RTM_NEWROUTE)
            return true;
        auto *rt = static_cast<rtmsg *>(NLMSG_DATA(h));
        if (rt->rtm_type != RTN_UNICAST)
            return true;
        QHostAddress dst(rt->rtm_family == AF_INET ? QStringLiteral("0.0.0.0") : QStringLiteral("::"));
        bool ours = false, named = false;
        int len = RTM_PAYLOAD(h);
        for (auto *a = RTM_RTA(rt); RTA_OK(a, len); a = RTA_NEXT(a, len)) {
            if (a->rta_type == RTA_DST)
                dst = rt->rtm_family == AF_INET ? QHostAddress(qFromBigEndian(*static_cast<quint32 *>(RTA_DATA(a))))
                                                : QHostAddress(static_cast<quint8 *>(RTA_DATA(a)));
            else if (a->rta_type == RTA_OIF) {
                named = true;
                ours = ours || *static_cast<int *>(RTA_DATA(a)) == idx;
            } else if (a->rta_type == RTA_MULTIPATH) {
                named = true;
                int ml = RTA_PAYLOAD(a);
                for (auto *nh = static_cast<rtnexthop *>(RTA_DATA(a)); RTNH_OK(nh, ml); ml -= NLMSG_ALIGN(nh->rtnh_len), nh = RTNH_NEXT(nh))
                    ours = ours || nh->rtnh_ifindex == idx;
            }
        }
        if (!named) { // a nexthop object: can't tell where it goes
            why = QStringLiteral("a route's interface can't be told");
            return false;
        }
        if (ours && !meshRoute(dst, rt->rtm_dst_len)) {
            why = QStringLiteral("%1 is a way to the internet (it routes %2/%3), not only a mesh").arg(n, dst.toString()).arg(rt->rtm_dst_len);
            return false;
        }
        return true;
    });
    return !err.isEmpty() ? err : why;
}
#endif

// "" when plain http to ip stays on this computer or goes out through a mesh interface;
// otherwise why it would not. (Answers are kept for a second: it runs before every request.)
inline QString viaMesh(const QHostAddress &raw, bool fresh = false) {
    const QHostAddress ip = unmapped(raw);
    if (ip.isLoopback())
        return {};
#ifdef Q_OS_LINUX
    static QMutex lock;
    static QHash<QString, QPair<qint64, QString>> cache;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QMutexLocker l(&lock);
    if (auto it = cache.constFind(ip.toString()); !fresh && it != cache.constEnd() && now - it->first < 1000)
        return it->second;
    const QString why = meshDevice(routeOif(ip));
    cache.insert(ip.toString(), {now, why});
    return why;
#else
    return QStringLiteral("plain http goes only through a mesh interface, which this system can't show");
#endif
}

// the base URL is plain http to an address that isn't loopback (so it needs viaMesh)
inline bool needsMesh(const QUrl &u, QHostAddress *ip = nullptr) {
    const QHostAddress a(u.host());
    if (u.scheme() != "http" || a.isNull() || unmapped(a).isLoopback())
        return false;
    if (ip)
        *ip = a;
    return true;
}

} // namespace MeshRoute
