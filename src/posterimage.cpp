#include "posterimage.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QImageReader>
#include <QLoggingCategory>
#include <QThreadPool>
#include <atomic>
#include <cstdio>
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

bool sameBytes(const QString &path, const QString &sha) {
    QFile f(path);
    QCryptographicHash h(QCryptographicHash::Sha256);
    return f.open(QIODevice::ReadOnly) && h.addData(&f) && QString::fromLatin1(h.result().toHex()) == sha;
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

class PosterResponse : public QQuickImageResponse {
public:
    QQuickTextureFactory *textureFactory() const override { return QQuickTextureFactory::textureFactoryForImage(m_image); }
    QString errorString() const override { return m_error; }

    void succeed(const QImage &image) { m_image = image; emit finished(); }
    void fail(const QString &why) { m_error = why.isEmpty() ? QStringLiteral("not a picture") : why; emit finished(); }

private:
    QImage m_image;
    QString m_error;
};

} // namespace

QImage decodeStrict(QIODevice *in, const QSize &requested, QString *why) {
    hookOnce();
    QImageReader reader(in);
    reader.setAutoTransform(true);
    const QSize full = reader.size();
    if (full.isValid() && requested.width() > 0 && full.width() > requested.width())
        reader.setScaledSize(QSize(requested.width(), qMax(1, int(qint64(full.height()) * requested.width() / full.width()))));
    t_strict = true;
    t_damage = 0;
    QImage image;
    const bool ok = reader.read(&image);
    t_strict = false;
    if (ok && t_damage == 0 && !image.isNull())
        return image;
    if (why)
        *why = ok ? QStringLiteral("the picture is damaged") : reader.errorString();
    return {};
}

QQuickImageResponse *PosterProvider::requestImageResponse(const QString &id, const QSize &requestedSize) {
    auto *response = new PosterResponse;
    // (a response lives until it says finished, cancelled or not: each path below says it once,
    // never before this returns)
    QMetaObject::invokeMethod(qApp, [backend = m_backend, id, requestedSize, response] {
        if (!backend)
            return response->fail(QStringLiteral("no server"));
        backend->cacheBlob(id, QStringLiteral("poster"), [id, requestedSize, response](const QString &path) {
            QThreadPool::globalInstance()->start([id, path, requestedSize, response] {
                QFile f(path);
                QString why;
                const QImage image = f.open(QIODevice::ReadOnly) ? decodeStrict(&f, requestedSize, &why) : QImage();
                f.close();
                if (image.isNull()) {
                    // (a copy damaged on its way is fetched again next time; the server's own
                    // damaged poster is kept, so it isn't downloaded at every look)
                    if (!sameBytes(path, id))
                        QFile::remove(path);
                    return response->fail(why);
                }
                response->succeed(image);
            });
        }, [response](const QString &why) { response->fail(why); });
    }, Qt::QueuedConnection);
    return response;
}
