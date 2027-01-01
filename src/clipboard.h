#pragma once

#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QGuiApplication>
#include <QMimeData>
#include <QObject>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include "canvasexport.h"

// Copy buttons put exactly this text on the clipboard (QML has no clipboard of its own).
class Clipboard : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE void copy(const QString &text) const { QGuiApplication::clipboard()->setText(text); }
    // clears the clipboard only if it still holds exactly this text (the credential copy's
    // expiry: something copied since wins, and stays)
    Q_INVOKABLE void clearIf(const QString &expected) const {
        QClipboard *c = QGuiApplication::clipboard();
        if (!expected.isEmpty() && c->text() == expected)
            c->clear();
    }
    // a credential's copy: the clipboard is cleared ms from now if it still holds exactly this
    // text. The text is kept here, at the copy — not read back from the button when the time
    // is up (the pane clears the shown credential long before), and the timer lives here, not
    // in a list row a model reload would destroy first. A newer credential copy takes its place.
    Q_INVOKABLE void expireIn(const QString &text, int ms) {
        if (text.isEmpty() || ms <= 0)
            return;
        m_expiring = text;
        if (!m_expiry) {
            m_expiry = new QTimer(this);
            m_expiry->setSingleShot(true);
            connect(m_expiry, &QTimer::timeout, this, [this] {
                clearIf(m_expiring);
                m_expiring.clear();
            });
            // (the timer ends with the app: a credential still waiting leaves the clipboard
            //  when the app quits, not never)
            connect(qGuiApp, &QCoreApplication::aboutToQuit, this, [this] {
                clearIf(m_expiring);
                m_expiring.clear();
            });
        }
        m_expiry->start(ms);
    }
    // A PNG, given as a data: URL (a design canvas's artboard drawn by its page), on the
    // clipboard: "" when it's there, else why not. It is offered as a picture, and as a file
    // called name to file managers, which paste only files. Only a PNG that reads as one is put there.
    Q_INVOKABLE QString copyImage(const QString &dataUrl, const QString &name) const {
        const QByteArray png = CanvasExport::png(dataUrl);
        if (png.isEmpty())
            return CanvasExport::tr("it isn't a picture");
        auto *mime = new QMimeData;
        mime->setData(QStringLiteral("image/png"), png); // (no setImageData: Wayland would get it encoded again)
        // (a file that can't be written leaves the picture alone; no text either way: a text field would paste the path)
        // In file managers' own format, not as text/uri-list too: with one, Qt's browsers give a page
        // no picture, and an app in a sandbox may not be able to read the file.
        if (const QString file = keepCopied(png, name); !file.isEmpty())
            mime->setData(QStringLiteral("x-special/gnome-copied-files"), "copy\n" + QUrl::fromLocalFile(file).toEncoded());
        QGuiApplication::clipboard()->setMimeData(mime);
        return {};
    }
    // where the files of copied pictures are: they outlive the copy, for a paste made later
    static QString copiedDir() { return QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + QStringLiteral("/copied"); }

private:
    // The newest 20 stay, two weeks at most (a clipboard history can hold older ones); the one
    // copied last always does.
    static QString keepCopied(const QByteArray &png, const QString &name) {
        const QDir dir(copiedDir());
        if (name.isEmpty() || name.contains(QLatin1Char('/')) || !dir.mkpath(QStringLiteral(".")))
            return {};
        QFile::setPermissions(dir.path(), QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
        const QString path = dir.filePath(name);
        if (!CanvasExport::write(path, png).isEmpty())
            return {};
        const QDateTime cutoff = QDateTime::currentDateTime().addDays(-14);
        int kept = 1;
        for (const QFileInfo &f : dir.entryInfoList(QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDir::Time))
            if (f.fileName() != name && (++kept > 20 || f.lastModified() < cutoff))
                QFile::remove(f.absoluteFilePath());
        return path;
    }
    QString m_expiring;          // the credential waiting to leave the clipboard
    QTimer *m_expiry = nullptr;  // (made on the first credential copy)
};
