#pragma once

#include <QImage>
#include <QPointer>
#include <QQuickAsyncImageProvider>

class Backend;
class QIODevice;

// A picture decoded strictly: null when the decoder saw anything wrong with the data. Qt's JPEG
// reader turns a truncated or corrupt file into a "good" image (grey or smeared below the damage,
// with only a logged warning), so that warning counts as a failure here.
QImage decodeStrict(QIODevice *in, const QSize &requested, QString *why = nullptr);
// Wraps the message handler installed so far (decodeStrict sees the decoder's warnings through
// it): call it after any qInstallMessageHandler of the app's own, which would replace it.
void hookOnce();

// "image://poster/<sha>": a video's poster blob, fetched into the attachment cache and decoded
// strictly, so a damaged one fails (the card shows its fallback) instead of showing garbage.
class PosterProvider : public QQuickAsyncImageProvider {
public:
    explicit PosterProvider(Backend *backend) : m_backend(backend) { hookOnce(); }
    QQuickImageResponse *requestImageResponse(const QString &id, const QSize &requestedSize) override;

private:
    QPointer<Backend> m_backend;
};
