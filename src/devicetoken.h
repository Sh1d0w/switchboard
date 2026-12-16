#pragma once

// Where the app keeps its device tokens (switchboard-core: docs/site/reference/client-contract.md,
// "Device tokens and pairing"): one 0600 JSON file in the config dir, mapping each server's
// address to the token this app holds for it and the device it belongs to. A token is shown once
// (at claim or pair) and stored here; the server keeps only its hash. Losing the file means
// pairing again — never a reason to keep a token anywhere else.

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QFileDevice>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>
#include <QVariantMap>

namespace DeviceToken {

struct Record {
    QString token;    // the sbd_… token, as shown once
    QString deviceId; // the device's id ("" when the server didn't name one)
    QString name;     // the device's name
    QString scope;    // owner | device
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
// but doesn't parse is moved aside (".corrupt") rather than read as empty: the next save would
// otherwise write over the other servers' records with no trace of what it replaced.
inline QVariantMap all() {
    QFile f(path());
    if (!f.open(QIODevice::ReadOnly))
        return {};
    const QByteArray raw = f.readAll();
    f.close();
    const QJsonDocument doc = QJsonDocument::fromJson(raw);
    if (!doc.isNull() && doc.isObject())
        return doc.object().toVariantMap();
    if (!raw.isEmpty())
        QFile::rename(path(), path() + ".corrupt");
    return {};
}

inline Record load(const QString &base) {
    const QVariantMap m = all().value(base).toMap();
    Record r;
    r.token = m.value("token").toString();
    r.deviceId = m.value("device_id").toString();
    r.name = m.value("name").toString();
    r.scope = m.value("scope").toString();
    return r;
}

// saves one server's record (the others stay)
inline bool save(const QString &base, const Record &r) {
    QVariantMap m = all();
    QJsonObject o;
    o.insert("token", r.token);
    o.insert("device_id", r.deviceId);
    o.insert("name", r.name);
    o.insert("scope", r.scope);
    m.insert(base, o.toVariantMap());
    QDir().mkpath(QFileInfo(path()).absolutePath());
    return writeAtomic(path(), QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Indented) + "\n");
}

inline bool remove(const QString &base) {
    QVariantMap m = all();
    if (!m.contains(base))
        return true;
    m.remove(base);
    return writeAtomic(path(), QJsonDocument(QJsonObject::fromVariantMap(m)).toJson(QJsonDocument::Indented) + "\n");
}

} // namespace DeviceToken