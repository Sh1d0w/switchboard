#include "prefs.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QStandardPaths>

namespace Prefs {

void setNames() {
    QCoreApplication::setOrganizationName(Organization);
    QCoreApplication::setApplicationName(Application);
}

bool migrateLegacy() {
    // The attachment cache moved too (CacheLocation now has the organization in it): the old
    // one only held copies, and its two-week cleanup no longer reaches it.
    QDir oldCache(QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + "/" + Application + "/attachments");
    if (oldCache.exists() && oldCache.absolutePath() != QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments")
        oldCache.removeRecursively();
    QSettings now;
    now.setFallbacksEnabled(false); // (only this file's own keys count)
    if (!now.allKeys().isEmpty())
        return false; // already in use, or migrated before
    QSettings old(QSettings::NativeFormat, QSettings::UserScope, LegacyOrganization, Application);
    old.setFallbacksEnabled(false);
    if (!QFile::exists(old.fileName()))
        return false;
    const QStringList keys = old.allKeys();
    for (const QString &key : keys)
        now.setValue(key, old.value(key));
    now.setValue("prefs/migratedFrom", old.fileName()); // done: the file has keys from now on
    now.sync();
    return now.status() == QSettings::NoError && !keys.isEmpty();
}

} // namespace Prefs
