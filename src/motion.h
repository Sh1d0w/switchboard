#pragma once

#include <QDBusConnection>
#include <QDBusVariant>
#include <QObject>

// Whether the desktop asks for reduced motion: the settings portal's org.freedesktop.appearance
// reduced-motion (1: reduced; no portal or no such key: no preference), read as the portal starts and followed.
class MotionPreference : public QObject {
    Q_OBJECT

public:
    explicit MotionPreference(const QDBusConnection &bus, QObject *parent = nullptr);
    bool reduced() const { return m_reduced; }

signals:
    void changed(bool reduced);

private slots:
    void settingChanged(const QString &group, const QString &key, const QDBusVariant &value);

private:
    void read();
    void set(bool reduced);
    QDBusConnection m_bus;
    bool m_reduced = false;
    bool m_told = false; // a change came: newer than the read's answer
};
