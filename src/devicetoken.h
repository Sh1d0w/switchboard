#pragma once

// Where the app keeps its device tokens (switchboard-core: docs/site/reference/client-contract.md,
// "Device tokens and pairing"): one 0600 JSON file in the config dir, mapping each server's
// address to the token this app holds for it and the device it belongs to. A token is shown once
// (at claim or pair) and stored here; the server keeps only its hash. Losing the file means
// pairing again — never a reason to keep a token anywhere else.

#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLockFile>
#include <QSaveFile>
#include <QString>
#include <QStringList>
#include <QVariantMap>

namespace DeviceToken {

struct Record {
    QString token;    // the sbd_… token, as shown once
    QString deviceId; // the device's id ("" when the server didn't name one)
    QString name;     // the device's name
    QString scope;    // owner | device (kept current from /whoami's security.device)
    QStringList caps; // the device's capabilities ("approve"), as /whoami last said
    bool valid() const { return !token.isEmpty(); }
};

// the file: $XDG_CONFIG_HOME/switchboard/device-tokens (0600), like the server choice files
// beside it (~/.config/switchboard/server, /local)
inline QString path() {
    return qEnvironmentVariable("XDG_CONFIG_HOME", QDir::homePath() + "/.config") + "/switchboard/device-tokens";
}

// written 0600 and committed atomically (QSaveFile's rename), so no read sees a loose mode, a
// half file — and a second save over an existing one goes through (QFile::rename refuses one on
// some filesystems)
inline bool writeAtomic(const QString &to, const QByteArray &data) {
    QSaveFile f(to);
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner);
    if (f.write(data) != data.size()) {
        f.cancelWriting();
        return false;
    }
    return f.commit();
}

// every record, keyed by the server's address ({} when there is no file). A file that exists
// but doesn't parse is moved aside rather than read as empty: the next save would otherwise
// write over the other servers' records with no trace of what it replaced. The aside name is
// unique (a second corruption must not fail on the first one's .corrupt — QFile::rename
// refuses an existing destination), and when the move fails the file is left where it is:
// save() then refuses to write over it (fileCorrupt() still sees it).
inline QVariantMap all() {
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = f.readAll();
    f.close();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isNull() && doc.isObject())
        return doc.object().toVariantMap();
    if (raw.isEmpty())
        return {};
    QString aside = path() + ".corrupt";
    if (QFile::exists(aside))
        aside += "-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss");
    for (int n = 1; n <= 10 && !QFile::rename(path(), aside); ++n)
        aside = path() + ".corrupt-" + QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss") + "-" + QString::number(n);
    return {};
}

// the file exists and doesn't parse (so a save would clobber records only it holds)
inline bool fileCorrupt() {
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly))
        return false;
    const QByteArray raw = f.readAll();
    f.close();
    if (raw.isEmpty())
        return false;
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    return doc.isNull() || !doc.isObject();
}

inline Record load(const QString &base) {
    const QVariantMap m = all().value(base).toMap();
    Record r;
    r.token = m.value("token").toString();
    r.deviceId = m.value("device_id").toString();
    r.name = m.value("name").toString();
    r.scope = m.value("scope").toString();
    r.caps = m.value("caps").toStringList();
    return r;
}

// The lock around a read-modify-write: two instances (a restart racing the old process, two
// windows) would otherwise read the same file and write over each other's records. It is held
// from before the read until the write has landed (QLockFile unlocks when it goes out of scope,
// so the caller keeps it for the whole operation); another writer holding it means no write.
inline bool lockFor(QLockFile &lock) {
    QDir().mkpath(QFileInfo(path()).absolutePath()); // (the lock file lives beside the token file)
    return lock.tryLock(200);
}
inline QString lockPath() { return path() + ".lock"; } // (per call: the config dir differs per process and per test)

// saves one server's record (the others stay)
inline bool save(const QString &base, const Record &r) {
    QLockFile lock(lockPath());
    if (!lockFor(lock))
        return false; // (another writer holds it: never clobber)
    QVariantMap m = all();
    if (fileCorrupt())
        return false; // (an unbacked-up corrupt file: never clobber)
    QJsonObject o;
    o.insert("token", r.token);
    o.insert("device_id", r.deviceId);
    o.insert("name", r.name);
    o.insert("scope", r.scope);
    o.insert("caps", QJsonArray::fromStringList(r.caps));
    m.insert(base, o.toVariantMap());
    return writeAtomic(path(), QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Indented) + "\n");
}

inline bool remove(const QString &base) {
    QLockFile lock(lockPath());
    if (!lockFor(lock))
        return false;
    QVariantMap m = all();
    if (!m.contains(base))
        return true;
    if (fileCorrupt())
        return false;
    m.remove(base);
    return writeAtomic(path(), QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Indented) + "\n");
}

} // namespace DeviceToken