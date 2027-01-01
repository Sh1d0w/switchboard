#pragma once

#include <QIODevice>
#include <QObject>
#include <QSaveFile>
#include <memory>

class QImage;
class QPainter;
class QPdfWriter;

// Writes all it is given to a file, or keeps why not: QPdfWriter drops what a full disk didn't take,
// and the file itself then reports no error.
class WholeWrites : public QIODevice {
public:
    explicit WholeWrites(QFileDevice *file) : m_file(file) { open(QIODevice::WriteOnly); }
    QString error;

protected:
    qint64 readData(char *, qint64) override { return -1; }
    qint64 writeData(const char *data, qint64 size) override;

private:
    QFileDevice *m_file;
};

// A design canvas's pictures as files. Its page draws each one as a PNG, a data: URL
// (ArtifactPanel): saved as it is, or put on the pages of a PDF, one a page. The page's word is
// checked: only a PNG that reads as one is written. Every call answers "" or why not.
class CanvasExport : public QObject {
    Q_OBJECT
public:
    explicit CanvasExport(QObject *parent = nullptr);
    ~CanvasExport() override;

    Q_INVOKABLE QString savePng(const QString &fileUrl, const QString &dataUrl) const;
    // A PDF, page by page (a page's picture is megabytes: never two of them at once). Nothing is
    // at fileUrl before finishPdf; cancelPdf, or a page that fails, leaves nothing.
    Q_INVOKABLE QString startPdf(const QString &fileUrl, const QString &title);
    // scale: the picture's pixels to one of the design's
    Q_INVOKABLE QString addPage(const QString &dataUrl, qreal scale);
    Q_INVOKABLE QString finishPdf();
    Q_INVOKABLE void cancelPdf();

    // the PNG in a data: URL, at most 64 MB; empty when it isn't one
    static QByteArray png(const QString &dataUrl, QImage *image = nullptr);
    static QString write(const QString &path, const QByteArray &bytes);

private:
    QString m_title;
    std::unique_ptr<QSaveFile> m_file;
    std::unique_ptr<WholeWrites> m_out;
    std::unique_ptr<QPdfWriter> m_pdf;
    std::unique_ptr<QPainter> m_painter;
};
