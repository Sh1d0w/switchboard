#pragma once

#include <QClipboard>
#include <QGuiApplication>
#include <QObject>

// Copy buttons put exactly this text on the clipboard (QML has no clipboard of its own).
class Clipboard : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    Q_INVOKABLE void copy(const QString &text) const { QGuiApplication::clipboard()->setText(text); }
};
