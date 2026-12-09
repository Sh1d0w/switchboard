#include "semver.h"

#include <QStringList>

namespace {

struct Version {
    long long core[3] = {0, 0, 0};
    QStringList pre;
    long long legacy = -1; // the r number of a 0.1.0.rN.gSHA build
};

bool allDigits(const QString &s) {
    if (s.isEmpty())
        return false;
    for (const QChar c : s)
        if (c < '0' || c > '9')
            return false;
    return true;
}

// a SemVer number: digits without a leading zero
bool numeric(const QString &s) { return allDigits(s) && (s.size() == 1 || s[0] != '0'); }

// a pre-release or build part: dot-separated, none empty, each of [0-9a-z-] (lower case only);
// a numeric pre-release identifier has no leading zero
bool identifiers(const QString &s, bool pre) {
    for (const QString &id : s.split('.')) {
        if (id.isEmpty())
            return false;
        for (const QChar c : id)
            if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '-'))
                return false;
        if (pre && allDigits(id) && !numeric(id))
            return false;
    }
    return true;
}

bool parse(QString s, Version *v) {
    s = s.trimmed();
    if (s.startsWith('v'))
        s.remove(0, 1);
    if (s.isEmpty())
        return false;
    QStringList parts = s.split('.');
    // 0.1.0.r142.g1e276b0[.dirty]: only with plain digits before it (0.2.0-rc.r5 is no such build)
    if (parts.size() >= 4 && allDigits(parts[2]) && parts[3].size() > 1 && parts[3][0] == 'r' && allDigits(parts[3].mid(1))) {
        bool ok = false;
        v->legacy = parts[3].mid(1).toLongLong(&ok);
        if (!ok)
            return false;
        s = parts.mid(0, 3).join('.');
    }
    if (const qsizetype plus = s.indexOf('+'); plus >= 0) {
        if (!identifiers(s.mid(plus + 1), false))
            return false;
        s = s.left(plus);
    }
    QString core = s;
    if (const qsizetype dash = s.indexOf('-'); dash >= 0) {
        if (!identifiers(s.mid(dash + 1), true))
            return false;
        v->pre = s.mid(dash + 1).split('.');
        core = s.left(dash);
    }
    const QStringList nums = core.split('.');
    if (nums.size() != 3)
        return false;
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        if (!numeric(nums[i]))
            return false;
        v->core[i] = nums[i].toLongLong(&ok);
        if (!ok)
            return false;
    }
    return true;
}

int sign(long long x) { return x < 0 ? -1 : x > 0 ? 1 : 0; }

// SemVer 2.0 §11: numbers by value, a number below a word, words in ASCII order
int comparePre(const QString &a, const QString &b) {
    const bool na = allDigits(a), nb = allDigits(b);
    if (na && nb) {
        if (a.size() != b.size()) // (no leading zeros: the longer is the larger, and no overflow)
            return sign(a.size() - b.size());
        return sign(QString::compare(a, b));
    }
    if (na)
        return -1;
    if (nb)
        return 1;
    return sign(QString::compare(a, b));
}

} // namespace

int SemVer::compare(const QString &a, const QString &b, bool *ok) {
    Version va, vb;
    const bool good = parse(a, &va) && parse(b, &vb);
    if (ok)
        *ok = good;
    if (!good)
        return 0;
    for (int i = 0; i < 3; ++i)
        if (va.core[i] != vb.core[i])
            return sign(va.core[i] - vb.core[i]);
    if (va.legacy >= 0 && vb.legacy >= 0)
        return sign(va.legacy - vb.legacy);
    if (va.pre.isEmpty() && vb.pre.isEmpty()) // a release outranks its pre-releases
        return 0;
    if (va.pre.isEmpty())
        return 1;
    if (vb.pre.isEmpty())
        return -1;
    for (int i = 0; i < va.pre.size() && i < vb.pre.size(); ++i)
        if (const int c = comparePre(va.pre[i], vb.pre[i]); c != 0)
            return c;
    return sign(va.pre.size() - vb.pre.size());
}

bool SemVer::isRelease(const QString &v) {
    if (v.isEmpty() || v.startsWith('v'))
        return false;
    for (const QChar c : v) // (it goes into paths and URLs: nothing else may pass)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || c == '.' || c == '-'))
            return false;
    Version p;
    if (!parse(v, &p) || p.legacy >= 0)
        return false;
    return !p.pre.contains("dev");
}

bool SemVer::isDev(const QString &v) {
    if (v == "dev")
        return true;
    if (v != v.trimmed() || v.startsWith('v'))
        return false;
    Version p;
    if (!parse(v, &p) || p.legacy >= 0)
        return false;
    return p.pre.contains("dev");
}

bool SemVer::isPrerelease(const QString &v) {
    Version p;
    return parse(v, &p) && p.legacy < 0 && !p.pre.isEmpty();
}
