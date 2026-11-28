#pragma once

#include <QObject>
#include <QString>

class Theme;

// Renders agent markdown (GitHub flavour) to styled rich text for QML Text/TextEdit:
// comfortable line height, paragraph and list spacing, heading sizes, tinted inline code,
// shaded code blocks, and theme colours. Qt's own MarkdownText has no styling hooks.
class Markdown : public QObject {
    Q_OBJECT
public:
    explicit Markdown(Theme *theme, QObject *parent = nullptr) : QObject(parent), m_theme(theme) {}
    Q_INVOKABLE QString render(const QString &markdown, int fontPixelSize) const;

private:
    Theme *m_theme;
};
