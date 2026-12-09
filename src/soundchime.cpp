#include "soundchime.h"

#include <QAudioDevice>
#include <QDir>
#include <QFile>
#include <QMediaDevices>
#include <QSoundEffect>
#include <QStandardPaths>
#include <QUrl>

SoundChime::SoundChime(QObject *parent) : Chime(parent) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString path = dir + "/chime.wav";
    const QByteArray wav = Chime::wav();
    if (!QDir().mkpath(dir))
        return;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly) || f.readAll() != wav) { // (missing, or an older build's)
        f.close();
        QFile out(path);
        if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate) || out.write(wav) != wav.size())
            return;
    }
    m_effect = new QSoundEffect(this);
    m_effect->setSource(QUrl::fromLocalFile(path));
    m_effect->setVolume(0.7f);
    connect(m_effect, &QSoundEffect::statusChanged, this, [this] {
        if (m_queued && m_effect->status() == QSoundEffect::Ready) {
            m_queued = false;
            play();
        }
    });
}

void SoundChime::play() {
    if (!m_effect || m_effect->isPlaying())
        return;
    if (m_effect->status() == QSoundEffect::Loading) {
        m_queued = true; // (plays once it's loaded)
        return;
    }
    const QAudioDevice out = QMediaDevices::defaultAudioOutput(); // (headphones plugged in since)
    if (!out.isNull() && out != m_effect->audioDevice())
        m_effect->setAudioDevice(out);
    m_effect->play();
}
