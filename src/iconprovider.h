#pragma once

#include <QHash>
#include <QMutex>
#include <QQuickImageProvider>

// "image://icon/<name>/<[aa]rrggbb>" (QML's colour form): a bundled Lucide icon (src/icons, ISC licence)
// drawn in that colour at the requested size, so icons stay crisp at any scale and
// follow the live theme. Unknown names draw nothing.
class IconProvider : public QQuickImageProvider {
public:
    IconProvider() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;

    // The SVG for an id with its colour applied (tests); empty if unknown.
    static QByteArray tinted(const QString &id);

private:
    static QByteArray source(const QString &name);
};
