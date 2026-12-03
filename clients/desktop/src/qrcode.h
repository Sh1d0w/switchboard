#pragma once

#include <QByteArray>
#include <QQuickPaintedItem>
#include <QVector>

// A QR code for text, drawn dark on white with its quiet zone, as large as the item allows
// in whole pixels per module. For the second factor's otpauth:// link: the secret never
// leaves the process (no image URL, no cache).
//   QrCode { text: uri; width: 200; height: 200 }
class QrCode : public QQuickPaintedItem {
    Q_OBJECT
    Q_PROPERTY(QString text READ text WRITE setText NOTIFY textChanged)
public:
    explicit QrCode(QQuickItem *parent = nullptr);
    QString text() const { return m_text; }
    void setText(const QString &text);
    void paint(QPainter *painter) override;

    // The modules of data's QR code (byte mode, error correction M, the smallest version that
    // holds it), row by row; size is set to the side. Empty when it doesn't fit (2331 bytes).
    static QVector<bool> encode(const QByteArray &data, int *size);

signals:
    void textChanged();

private:
    QString m_text;
    QVector<bool> m_modules;
    int m_size = 0;
};
