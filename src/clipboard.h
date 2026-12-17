#pragma once

#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QObject>
#include <QTimer>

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
    // clipboard as a picture: "" when it's there, else why not. Only a PNG that reads as one is
    // put there (the page's word is checked), at most 64 MB of it.
    Q_INVOKABLE QString copyImage(const QString &dataUrl) const {
        static const QString prefix = QStringLiteral("data:image/png;base64,");
        if (!dataUrl.startsWith(prefix) || dataUrl.size() > 90 * 1024 * 1024)
            return tr("it isn't a picture");
        const QByteArray png = QByteArray::fromBase64(QStringView(dataUrl).mid(prefix.size()).toLatin1());
        QImage img;
        if (png.size() > 64 * 1024 * 1024 || !img.loadFromData(png, "PNG") || img.isNull())
            return tr("it isn't a picture");
        auto *mime = new QMimeData;
        mime->setImageData(img);
        mime->setData(QStringLiteral("image/png"), png); // (the picture as it was drawn, for apps that take PNG)
        QGuiApplication::clipboard()->setMimeData(mime);
        return {};
    }

private:
    QString m_expiring;          // the credential waiting to leave the clipboard
    QTimer *m_expiry = nullptr;  // (made on the first credential copy)
};
