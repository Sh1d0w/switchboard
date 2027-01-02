#include "blobplayer.h"

#include <QVideoFrame>
#include <QVideoSink>
#include <algorithm>
#include <utility>

BlobPlayer::BlobPlayer(QObject *parent) : QMediaPlayer(parent) {
    m_tick.setInterval(100);
    connect(&m_tick, &QTimer::timeout, this, &BlobPlayer::tick);
    connect(this, &QMediaPlayer::playbackStateChanged, this, [this] {
        watch();
        if (!m_held)
            emit runningChanged();
    });
    connect(this, &QMediaPlayer::positionChanged, this, &BlobPlayer::moved);
    connect(this, &QMediaPlayer::errorOccurred, this, [this](Error, const QString &why) { giveUp(why, false); });
    connect(this, &QMediaPlayer::videoOutputChanged, this, [this] {
        disconnect(m_frames);
        if (QVideoSink *sink = videoSink())
            m_frames = connect(sink, &QVideoSink::videoFrameChanged, this, [this](const QVideoFrame &f) {
                if (!f.isValid())
                    return;
                m_lastFrame.start();
                m_shown = f.startTime() / 1000;
                if (!std::exchange(m_framed, true))
                    rebase();
                m_jumped = false;
                setPictured(true);
                if (!m_held)
                    setWaiting(false);
            });
    });
}

BlobPlayer::~BlobPlayer() {
    blockSignals(true); // (what listens is going too)
    release();
}

void BlobPlayer::setBlobs(Backend *b) {
    if (m_backend == b)
        return;
    m_backend = b;
    emit blobsChanged();
    if (m_handle == 0 && !m_stream && !m_video.isEmpty())
        open();
}

void BlobPlayer::setVideo(const QUrl &video) {
    if (m_video == video)
        return;
    release();
    m_video = video;
    emit videoChanged();
    open();
}

void BlobPlayer::open() {
    m_failed = false;
    m_received = 0;
    m_total = -1;
    emit progressed();
    if (m_video.scheme() != Backend::videoScheme) {
        setSource(m_video);
        emit progressed();
        return;
    }
    if (!m_backend)
        return;
    const int handle = m_handle = m_backend->newBlobHandle();
    m_backend->cacheBlob(
        m_video.path().section('/', 1, 1), m_video.path().section('/', 2),
        [this, self = QPointer(this), handle](const QString &path) {
            if (!self || handle != m_handle)
                return;
            m_handle = 0;
            if (m_stream) { // (it plays on from the same file)
                emit progressed();
                return;
            }
            if (m_parts) // (all of it came at once)
                disconnect(m_parts.get(), nullptr, this, nullptr);
            m_parts.reset();
            setSource(QUrl::fromLocalFile(path));
            emit progressed();
            doAsked();
        },
        [this, self = QPointer(this), handle](const QString &why) {
            if (!self || handle != m_handle)
                return;
            if (!m_stream)
                return giveUp(why, true);
            m_handle = 0;
            m_lost = why.isEmpty() ? tr("unknown error") : why;
        },
        [this, self = QPointer(this), handle](qint64 received, qint64 total) {
            if (!self || handle != m_handle)
                return;
            m_received = double(received);
            m_total = double(total);
            emit progressed();
        },
        handle,
        [this, self = QPointer(this), handle](const std::shared_ptr<BlobParts> &parts) {
            if (!self || handle != m_handle)
                return;
            m_parts = parts;
            // (its size first: the media backend takes a device without one for an empty file)
            if (parts->total() >= 0)
                startStream();
            else
                connect(parts.get(), &BlobParts::totalKnown, this, &BlobPlayer::startStream, Qt::ConnectionType(Qt::QueuedConnection | Qt::SingleShotConnection));
        });
}

QVariantList BlobPlayer::downloaded() const {
    if (m_parts)
        return m_parts->spans();
    return QMediaPlayer::source().isEmpty() ? QVariantList() : QVariantList{QPointF(0, 1)};
}

void BlobPlayer::startStream() {
    if (m_stream || !m_parts || m_parts->total() < 0) // (a call still queued for the last video's)
        return;
    m_stream = std::make_unique<BlobStream>(m_parts);
    m_framed = false;
    m_position = 0;
    setSourceDevice(m_stream.get());
    doAsked();
    m_lastFrame.start();
    m_tick.start();
}

void BlobPlayer::doAsked() {
    const auto asked = std::exchange(m_asked, Nothing);
    if (asked == Play)
        QMediaPlayer::play();
    else if (asked == Pause)
        QMediaPlayer::pause();
}

// (the reads end first, or the thread they hold never does)
void BlobPlayer::release() {
    m_tick.stop();
    // (taken first: setSource() says it stopped, and watch() would start the timer for it again)
    auto stream = std::move(m_stream);
    if (stream)
        stream->abort();
    if (m_parts)
        disconnect(m_parts.get(), nullptr, this, nullptr);
    if (stream || !QMediaPlayer::source().isEmpty())
        setSource(QUrl());
    stream.reset(); // (before the fetch is cancelled: a reader left would keep its file as it is)
    m_parts.reset();
    if (const int handle = std::exchange(m_handle, 0); handle && m_backend)
        m_backend->cancelBlobFetch(handle);
    m_asked = Nothing;
    m_lost.clear();
    m_jumped = false;
    setWaiting(false);
    setPictured(false);
    if (std::exchange(m_held, false))
        emit runningChanged();
}

void BlobPlayer::giveUp(const QString &why, bool download) {
    if (std::exchange(m_failed, true) || m_video.isEmpty())
        return;
    // (not from inside the media backend's own signal: release() takes it apart)
    QMetaObject::invokeMethod(this, [this, why, download, video = m_video] {
        if (!m_failed || video != m_video)
            return;
        release();
        emit failed(why, download);
    }, Qt::QueuedConnection);
}

void BlobPlayer::play() {
    if (m_failed) {
        release();
        open();
    }
    if (m_handle && !m_stream) {
        m_asked = Play;
    } else if (!m_held) {
        m_lastFrame.start();
        rebase();
        QMediaPlayer::play();
    }
}

void BlobPlayer::pause() {
    if (m_handle && !m_stream)
        m_asked = Pause;
    else if (!m_held)
        QMediaPlayer::pause();
    else { // (it is paused already)
        m_held = false;
        setWaiting(false);
        emit runningChanged();
    }
}

void BlobPlayer::stop() {
    m_asked = Nothing;
    if (std::exchange(m_held, false)) {
        setWaiting(false);
        emit runningChanged();
    }
    if (!m_stream || m_parts->complete())
        return QMediaPlayer::stop();
    release();
    open();
}

void BlobPlayer::setWaiting(bool on) {
    if (m_waiting == on)
        return;
    m_waiting = on;
    emit waitingChanged();
}

void BlobPlayer::setPictured(bool on) {
    if (m_pictured == on)
        return;
    m_pictured = on;
    emit picturedChanged();
}

void BlobPlayer::moved(qint64 position) {
    // (a jump, not playing on: its first frame may be far from here in the file)
    if (position < m_position || position - m_position > 1500 || playbackState() != PlayingState) {
        m_framed = false;
        m_jumped = true;
        m_lastFrame.start();
        watch();
    }
    m_position = position;
}

void BlobPlayer::rebase() {
    m_since.start();
    m_from = position();
}

void BlobPlayer::watch() {
    if (m_stream && !m_tick.isActive())
        m_tick.start();
}

// The media backend plays slower when bytes trickle in, and faster to catch up: hold it instead.
void BlobPlayer::tick() {
    const BlobParts::Reader r = m_stream->state();
    const bool complete = m_parts->complete();
    const qint64 ahead = m_parts->missingFrom(r.at) - r.at; // here, not read yet
    if (!m_lost.isEmpty() && ahead == 0 && (m_held || m_waiting || !m_pictured)) {
        m_tick.stop();
        return giveUp(m_lost, true);
    }
    if (m_held) {
        const double perSecond = duration() > 0 ? m_parts->total() * 1000.0 / duration() : 0;
        const qint64 enough = std::max<qint64>(64 * 1024, qint64(2 * perSecond * std::max(1.0, playbackRate())));
        if (r.at < m_heldAt || r.at > m_heldAt + 2 * enough) // (jumped meanwhile)
            m_heldAt = r.at;
        // (bytes it leaves unread: the media backend's own buffer is full)
        m_unread = ahead > 0 && r.waiting < 0 ? m_unread + 1 : 0;
        if (complete || !m_lost.isEmpty() || m_unread >= 3 || r.at + ahead - m_heldAt >= enough) {
            if (!m_jumped && m_shown >= 0) // (its clock ran on while it had no frame to show)
                setPosition(m_shown);
            m_framed = false;
            m_lastFrame.start();
            QMediaPlayer::play();
            m_held = false; // (after it: running stays true)
            setWaiting(false);
        }
    } else if (complete) {
        m_tick.stop();
        setWaiting(false);
    } else if (playbackState() == PlayingState && m_framed) {
        if (ahead >= 32 * 1024) {
            rebase();
        } else if (m_since.elapsed() * playbackRate() - double(position() - m_from) > 300) {
            m_heldAt = r.at;
            m_unread = 0;
            m_held = true; // (before it: running stays true)
            QMediaPlayer::pause();
            setWaiting(true);
        }
    } else if (ahead == 0 && m_lastFrame.elapsed() >= 400 && (playbackState() == PlayingState || m_jumped)) {
        setWaiting(true);
    } else if (playbackState() != PlayingState && !m_jumped && !m_waiting && m_pictured) {
        m_tick.stop(); // (until it plays or jumps)
    }
}
