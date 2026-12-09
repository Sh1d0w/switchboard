#pragma once

#include "notifier.h"

class QSoundEffect;

// The chime through Qt Multimedia (the app's build only: the tests use a stand-in). The sound is
// Chime::wav(), written to the cache and loaded when the app starts. It plays on the system's
// current output at a set level under the system volume, and never over itself.
class SoundChime : public Chime {
    Q_OBJECT
public:
    explicit SoundChime(QObject *parent = nullptr);
    void play() override;

private:
    QSoundEffect *m_effect = nullptr;
    bool m_queued = false; // asked for while it still loads
};
