#include "motion.h"

#include <QDBusArgument>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QMap>
#include <QVariantMap>

static const QString Service = QStringLiteral("org.freedesktop.portal.Desktop");
static const QString Path = QStringLiteral("/org/freedesktop/portal/desktop");
static const QString Iface = QStringLiteral("org.freedesktop.portal.Settings");
static const QString Group = QStringLiteral("org.freedesktop.appearance");
static const QString Key = QStringLiteral("reduced-motion");

MotionPreference::MotionPreference(const QDBusConnection &connection, QObject *parent) : QObject(parent), m_bus(connection) {
    if (!m_bus.isConnected())
        return;
    m_bus.connect(Service, Path, Iface, "SettingChanged", this, SLOT(settingChanged(QString, QString, QDBusVariant)));
    // (an app started at login can be there before the portal)
    auto *owner = new QDBusServiceWatcher(Service, m_bus, QDBusServiceWatcher::WatchForRegistration, this);
    connect(owner, &QDBusServiceWatcher::serviceRegistered, this, &MotionPreference::read);
    read();
}

void MotionPreference::read() {
    m_told = false;
    // (ReadAll: in every version of the portal, and no error for a key it doesn't have)
    QDBusMessage m = QDBusMessage::createMethodCall(Service, Path, Iface, "ReadAll");
    m << QStringList{Group};
    auto *w = new QDBusPendingCallWatcher(m_bus.asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (m_told || r.type() != QDBusMessage::ReplyMessage || r.signature() != QLatin1String("a{sa{sv}}"))
            return;
        QMap<QString, QVariantMap> all;
        r.arguments().constFirst().value<QDBusArgument>() >> all;
        set(all.value(Group).value(Key).toUInt() == 1);
    });
}

void MotionPreference::settingChanged(const QString &group, const QString &key, const QDBusVariant &value) {
    if (group != Group || key != Key)
        return;
    m_told = true;
    set(value.variant().toUInt() == 1);
}

void MotionPreference::set(bool reduced) {
    if (reduced == m_reduced)
        return;
    m_reduced = reduced;
    emit changed(reduced);
}
