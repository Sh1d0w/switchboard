#include "canvasexport.h"

#include <QImage>
#include <QMarginsF>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QUrl>

CanvasExport::CanvasExport(QObject *parent) : QObject(parent) {}
CanvasExport::~CanvasExport() { cancelPdf(); }

qint64 WholeWrites::writeData(const char *data, qint64 size) {
    for (qint64 done = 0; done < size && error.isEmpty();) {
        const qint64 n = m_file->write(data + done, size - done);
        if (n <= 0)
            error = m_file->errorString();
        done += n;
    }
    return error.isEmpty() ? size : -1;
}

QByteArray CanvasExport::png(const QString &dataUrl, QImage *image) {
    static const QString prefix = QStringLiteral("data:image/png;base64,");
    if (!dataUrl.startsWith(prefix) || dataUrl.size() > 90 * 1024 * 1024)
        return {};
    const QByteArray bytes = QByteArray::fromBase64(QStringView(dataUrl).mid(prefix.size()).toLatin1());
    QImage img;
    if (bytes.size() > 64 * 1024 * 1024 || !img.loadFromData(bytes, "PNG") || img.isNull())
        return {};
    if (image)
        *image = img;
    return bytes;
}

QString CanvasExport::write(const QString &path, const QByteArray &bytes) {
    QSaveFile f(path);
    f.setDirectWriteFallback(true); // (a folder where only the file itself can be written)
    if (!f.open(QIODevice::WriteOnly))
        return f.errorString();
    WholeWrites out(&f);
    out.write(bytes);
    if (!out.error.isEmpty())
        f.cancelWriting();
    else if (!f.commit())
        return f.errorString();
    return out.error;
}

QString CanvasExport::savePng(const QString &fileUrl, const QString &dataUrl) const {
    const QByteArray bytes = png(dataUrl);
    if (bytes.isEmpty())
        return tr("it isn't a picture");
    return write(QUrl(fileUrl).toLocalFile(), bytes);
}

QString CanvasExport::startPdf(const QString &fileUrl, const QString &title) {
    cancelPdf();
    m_file = std::make_unique<QSaveFile>(QUrl(fileUrl).toLocalFile());
    if (!m_file->open(QIODevice::WriteOnly)) {
        const QString why = m_file->errorString();
        cancelPdf();
        return why;
    }
    m_title = title;
    return {};
}

QString CanvasExport::addPage(const QString &dataUrl, qreal scale) {
    if (!m_file)
        return tr("no PDF was started");
    QImage img;
    if (png(dataUrl, &img).isEmpty()) {
        cancelPdf();
        return tr("it isn't a picture");
    }
    // a CSS pixel is 3/4 of a point; a PDF page is at most 14,400 points a side
    QSizeF points = QSizeF(img.size()) / (scale > 0 ? scale : 1) * 0.75;
    if (const qreal most = qMax(points.width(), points.height()); most > 14400)
        points *= 14400 / most;
    const QPageSize size(points, QPageSize::Point, QString(), QPageSize::ExactMatch);
    bool ok;
    if (!m_pdf) { // (the first page's size is set before the painter begins)
        m_out = std::make_unique<WholeWrites>(m_file.get());
        m_pdf = std::make_unique<QPdfWriter>(m_out.get());
        m_pdf->setTitle(m_title);
        m_pdf->setCreator(QStringLiteral("Switchboard"));
        m_pdf->setPageMargins(QMarginsF());
        m_pdf->setPageSize(size);
        m_painter = std::make_unique<QPainter>();
        ok = m_painter->begin(m_pdf.get());
        m_painter->setRenderHint(QPainter::LosslessImageRendering); // (else JPEG, which blurs text)
    } else {
        ok = m_pdf->setPageSize(size) && m_pdf->newPage();
    }
    if (ok)
        m_painter->drawImage(QRectF(0, 0, m_pdf->width(), m_pdf->height()), img);
    if (!ok || !m_out->error.isEmpty()) {
        const QString why = !m_out->error.isEmpty() ? m_out->error : tr("the page couldn't be written");
        cancelPdf();
        return why;
    }
    return {};
}

QString CanvasExport::finishPdf() {
    if (!m_pdf) {
        cancelPdf();
        return tr("it has no pages");
    }
    const bool ok = m_painter->end();
    m_painter.reset();
    m_pdf.reset();
    QString why = m_out->error;
    if (!why.isEmpty())
        m_file->cancelWriting();
    else if (!ok || !m_file->commit())
        why = m_file->error() != QFileDevice::NoError ? m_file->errorString() : tr("the file couldn't be written");
    m_out.reset();
    m_file.reset();
    return why;
}

void CanvasExport::cancelPdf() {
    if (m_file)
        m_file->cancelWriting();
    m_painter.reset(); // (ends into the cancelled file, before the writer and the file go)
    m_pdf.reset();
    m_out.reset();
    m_file.reset();
}
