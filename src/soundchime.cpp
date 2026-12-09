#include "soundchime.h"

#include <QAudioDevice>
#include <QDir>
#include <QMediaDevices>
#include <QSoundEffect>
#include <QStandardPaths>
#include <QUrl>

SoundChime::SoundChime(QObject *parent) : Chime(parent) {
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    const QString path = dir + "/chime.wav";
    // (missing, or an older build's; whole or not at all: a second window starting now loads it too)
    if (!QDir().mkpath(dir) || !writeCacheFile(path, Chime::wav())) {
        qWarning("The chime couldn't be written to %s: notifications stay silent", qPrintable(path));
        return;
    }
    m_effect = new QSoundEffect(this);
    connect(m_effect, &QSoundEffect::statusChanged, this, [this] {
        const QSoundEffect::Status st = m_effect->status();
        if (st == QSoundEffect::Error) { // (it never becomes Ready: nothing waits for it)
            m_queued = false;
            qWarning("The chime didn't load: notifications stay silent");
        } else if (st == QSoundEffect::Ready && m_queued) {
            m_queued = false;
            play();
        }
    });
    m_effect->setVolume(0.7f);
    m_effect->setSource(QUrl::fromLocalFile(path));
}

void SoundChime::play() {
    if (!m_effect || m_effect->status() == QSoundEffect::Error || m_effect->isPlaying())
        return;
    if (m_effect->status() == QSoundEffect::Loading) {
        m_queued = true; // (plays once it's loaded)
        return;
    }
    // The output of this moment (headphones plugged in since). None at all (no sound card, no
    // sound server): nothing to play on, and Qt would only complain.
    const QAudioDevice out = QMediaDevices::defaultAudioOutput();
    if (out.isNull())
        return;
    if (out != m_effect->audioDevice())
        m_effect->setAudioDevice(out);
    m_effect->play();
}
