#pragma once

#include <QElapsedTimer>
#include <QMediaPlayer>
#include <QPointer>
#include <QTimer>
#include <memory>

#include "backend.h"
#include "blobparts.h"

// QML's MediaPlayer for the server's videos: it plays one from the attachment cache, or while it
// downloads into it (BlobParts: a jump ahead fetches that part first). The media backend never
// gets the server's address: it would fetch outside the app's network guard. `video` is
// Backend::videoUrl()'s, or a local file's (`source` is the media backend's own: leave it).
//
// A read that waits for bytes holds the media backend's thread, and stop(), another source and
// the destructor join that thread on this one, where the bytes come in: each lets go of the
// stream first.
class BlobPlayer : public QMediaPlayer {
    Q_OBJECT
    Q_PROPERTY(QUrl video READ video WRITE setVideo NOTIFY videoChanged)
    Q_PROPERTY(Backend *blobs MEMBER m_backend WRITE setBlobs NOTIFY blobsChanged)
    // playing as the user sees it: also while it waits for more of the video
    Q_PROPERTY(bool running READ running NOTIFY runningChanged)
    Q_PROPERTY(bool waiting READ waiting NOTIFY waitingChanged) // the picture waits for bytes on their way
    Q_PROPERTY(bool pictured READ pictured NOTIFY picturedChanged) // a frame of the video has shown
    Q_PROPERTY(double received READ received NOTIFY progressed)
    Q_PROPERTY(double total READ total NOTIFY progressed) // (-1: not known yet)
    Q_PROPERTY(QVariantList downloaded READ downloaded NOTIFY progressed) // (BlobParts::spans)
public:
    explicit BlobPlayer(QObject *parent = nullptr);
    ~BlobPlayer() override;

    QUrl video() const { return m_video; }
    void setVideo(const QUrl &video);
    void setBlobs(Backend *b);
    bool running() const { return m_held || playbackState() == PlayingState; }
    bool waiting() const { return m_waiting; }
    bool pictured() const { return m_pictured; }
    double received() const { return m_received; }
    double total() const { return m_total; }
    QVariantList downloaded() const;

    // (these stand in for QMediaPlayer's own: QML finds them first)
    Q_INVOKABLE void play();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void stop();

signals:
    void videoChanged();
    void blobsChanged();
    void runningChanged();
    void waitingChanged();
    void picturedChanged();
    void progressed();
    // it won't play: the download failed (after a few tries), or the file isn't one it can play
    void failed(const QString &why, bool download);

private:
    void open();
    void release();
    void startStream();
    void giveUp(const QString &why, bool download);
    void doAsked();
    void setWaiting(bool on);
    void setPictured(bool on);
    void tick();
    void moved(qint64 position);
    void rebase();

    QUrl m_video;
    QPointer<Backend> m_backend;
    int m_handle = 0;
    std::shared_ptr<BlobParts> m_parts;
    std::unique_ptr<BlobStream> m_stream;
    enum { Nothing, Play, Pause } m_asked = Nothing; // before the media backend had the file
    bool m_failed = false;
    QString m_lost; // why the rest won't come: said once playing gets there
    bool m_held = false; // paused by itself: the bytes ran out
    bool m_waiting = false;
    bool m_pictured = false;
    qint64 m_heldAt = 0; // where the reader was then
    int m_unread = 0;
    double m_received = 0, m_total = -1;
    QTimer m_tick;
    QElapsedTimer m_lastFrame;
    bool m_framed = false; // a frame came since the last jump
    bool m_jumped = false; // (paused) the frame of the last jump is still to come
    qint64 m_position = 0;
    qint64 m_shown = -1; // the time of the frame on screen
    QElapsedTimer m_since; // playing at its own speed since then,
    qint64 m_from = 0;     // from here
    QMetaObject::Connection m_frames;
};
