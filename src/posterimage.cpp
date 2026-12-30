#include "posterimage.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QImageReader>
#include <QLoggingCategory>
#include <QThreadPool>
#include <atomic>
#include <cstdio>
#include <limits>
#include <memory>
#include <mutex>

#include "backend.h"

namespace {

constexpr char jpegCategory[] = "qt.gui.imageio.jpeg";
thread_local bool t_strict = false;
thread_local int t_damage = 0;
std::atomic<QtMessageHandler> s_nextHandler = nullptr;
std::atomic<QLoggingCategory::CategoryFilter> s_nextFilter = nullptr;

void noteDamage(QtMsgType type, const QMessageLogContext &ctx, const QString &msg) {
    if (t_strict && ctx.category && qstrcmp(ctx.category, jpegCategory) == 0)
        ++t_damage;
    if (QtMessageHandler next = s_nextHandler.load())
        next(type, ctx, msg);
    else // (only while hookOnce is still storing the previous handler)
        std::fprintf(stderr, "%s\n", qPrintable(qFormatLogMessage(type, ctx, msg)));
}

// (the warning is the only sign of damage, so it stays on whatever the logging rules say)
void keepJpegWarnings(QLoggingCategory *category) {
    if (QLoggingCategory::CategoryFilter next = s_nextFilter.load())
        next(category);
    if (qstrcmp(category->categoryName(), jpegCategory) == 0)
        category->setEnabled(QtWarningMsg, true);
}

bool sameBytes(QFile *f, const QString &sha) {
    QCryptographicHash h(QCryptographicHash::Sha256);
    return f->seek(0) && h.addData(f) && QString::fromLatin1(h.result().toHex()) == sha;
}

} // namespace

void hookOnce() {
    static std::once_flag once;
    std::call_once(once, [] {
        s_nextHandler = qInstallMessageHandler(noteDamage);
        s_nextFilter = QLoggingCategory::installFilter(keepJpegWarnings);
    });
}

namespace {

class BlobImageResponse : public QQuickImageResponse {
public:
    explicit BlobImageResponse(QPointer<Backend> backend) : m_backend(std::move(backend)) {}
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }

    void succeed(const QImage &image) { m_image = image; emit finished(); }
    void fail(const QString &why) { m_error = why.isEmpty() ? QStringLiteral("not a picture") : why; emit finished(); }

    // (on the image loader's thread; whoever has the download says finished, so not twice)
    void cancel() override {
        QMetaObject::invokeMethod(qApp, [this, backend = m_backend, handle = handle] {
            if (backend && backend->cancelBlobFetch(*handle))
                fail(QStringLiteral("cancelled"));
        }, Qt::QueuedConnection);
    }
    const std::shared_ptr<int> handle = std::make_shared<int>(0); // (main thread)

private:
    QPointer<Backend> m_backend;
    QImage m_image;
    QString m_error;
};

} // namespace

// (never larger than the picture: it is scaled down to fit the width asked for, and the height when one is)
static bool decode(QImageReader &reader, const QSize &requested, QImage *image) {
    const QSize full = reader.size();
    if (full.isValid() && requested.width() > 0) {
        const QSize fit = full.scaled(requested.width(), requested.height() > 0 ? requested.height() : std::numeric_limits<int>::max(), Qt::KeepAspectRatio);
        if (fit.width() < full.width())
            reader.setScaledSize(fit.expandedTo(QSize(1, 1)));
    }
    return reader.read(image) && !image->isNull();
}

QImage decodeStrict(QIODevice *in, const QSize &requested, QString *why) {
    hookOnce();
    QImageReader reader(in);
    reader.setAutoTransform(true);
    t_strict = true;
    t_damage = 0;
    QImage image;
    const bool ok = decode(reader, requested, &image);
    t_strict = false;
    if (ok && t_damage == 0)
        return image;
    if (why)
        *why = ok ? QStringLiteral("the picture is damaged") : reader.errorString();
    return {};
}

static QImage decodePicture(QIODevice *in, const QSize &requested, QString *why) {
    QImageReader reader(in);
    QImage image;
    if (decode(reader, requested, &image))
        return image;
    *why = reader.errorString();
    return {};
}

QQuickImageResponse *BlobImageProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    auto *response = new BlobImageResponse(m_backend);
    // (a response lives until it says finished, cancelled or not: each path below says it once,
    // never before this returns)
    QMetaObject::invokeMethod(qApp, [backend = m_backend, kind = m_kind, id, requestedSize, response] {
        if (!backend)
            return response->fail(QStringLiteral("no server"));
        *response->handle = backend->newBlobHandle();
        backend->cacheBlob(id, kind == Poster ? QStringLiteral("poster") : QStringLiteral("picture"), [kind, id, requestedSize, response](const QString &path) {
            // (opened and removed on this thread: another look at a damaged copy may be reading it)
            auto f = std::make_shared<QFile>(path);
            if (!f->open(QIODevice::ReadOnly))
                return response->fail(f->errorString());
            QThreadPool::globalInstance()->start([kind, id, path, f, requestedSize, response] {
                QString why;
                const QImage image = kind == Poster ? decodeStrict(f.get(), requestedSize, &why) : decodePicture(f.get(), requestedSize, &why);
                if (image.isNull()) {
                    // (a copy damaged on its way is fetched again next time; the server's own
                    // damaged file is kept, so it isn't downloaded at every look)
                    if (!sameBytes(f.get(), id))
                        QMetaObject::invokeMethod(qApp, [path] { QFile::remove(path); }, Qt::QueuedConnection);
                    return response->fail(why);
                }
                response->succeed(image);
            });
        }, [response](const QString &why) { response->fail(why); }, nullptr, *response->handle);
    }, Qt::QueuedConnection);
    return response;
}
