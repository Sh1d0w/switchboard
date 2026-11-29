#include "iconprovider.h"

#include <QFile>
#include <QPainter>
#include <QRegularExpression>
#include <QSvgRenderer>

QByteArray IconProvider::source(const QString &name) {
    static QMutex lock; // providers are called from QML's image loader threads
    static QHash<QString, QByteArray> cache;
    QMutexLocker locker(&lock);
    if (auto it = cache.constFind(name); it != cache.constEnd())
        return *it;
    static const QRegularExpression valid("^[a-z0-9-]{1,48}$");
    QByteArray svg;
    if (valid.match(name).hasMatch()) {
        QFile f(":/icons/" + name + ".svg");
        if (f.open(QIODevice::ReadOnly))
            svg = f.readAll();
    }
    cache.insert(name, svg);
    return svg;
}

QByteArray IconProvider::tinted(const QString &id) {
    const QString name = id.section('/', 0, 0);
    QString hex = id.section('/', 1, 1);
    static const QRegularExpression rgb("^[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$");
    if (!rgb.match(hex).hasMatch())
        hex = "000000";
    QByteArray svg = source(name);
    if (svg.isEmpty())
        return {};
    // aarrggbb (QML's own form) isn't SVG 1.1: colour and opacity go separately
    const QByteArray color = "#" + hex.right(6).toLatin1();
    svg.replace("currentColor", color);
    if (hex.size() == 8) {
        const double a = hex.left(2).toInt(nullptr, 16) / 255.0;
        svg.replace("<svg", "<svg opacity=\"" + QByteArray::number(a, 'f', 3) + "\"");
    }
    return svg;
}

QImage IconProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    const QSize px = requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(24, 24);
    if (size)
        *size = px;
    QImage img(px, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QSvgRenderer svg(tinted(id));
    if (svg.isValid()) {
        QPainter p(&img);
        p.setRenderHint(QPainter::Antialiasing);
        svg.render(&p);
    }
    return img;
}
