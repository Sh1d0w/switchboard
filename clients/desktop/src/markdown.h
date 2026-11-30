#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <functional>

#include "highlighter.h"

class Theme;
class QTextDocument;

// Renders agent markdown (GitHub flavour) to styled rich text for QML Text/TextEdit:
// comfortable line height, paragraph and list spacing, heading sizes, tinted inline code,
// shaded code blocks, and theme colours. Qt's own MarkdownText has no styling hooks.
//
// An answer is shown as segments: prose (rendered here) and fenced code blocks, which QML
// shows as their own CodeBlock items with highlight()ed code.
class Markdown : public QObject {
    Q_OBJECT
    // Bumped after a theme change has refreshed the colours and dropped the caches. QML that
    // shows segments() or highlight() binds to this, not to the theme: bindings on the theme
    // are notified before this object hears of the change, and would get the old colours.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    explicit Markdown(Theme *theme, QObject *parent = nullptr);
    int revision() const { return m_revision; }
    Q_INVOKABLE QString render(const QString &markdown, int fontPixelSize) const;
    // render(), kept: for finished text shown again and again (a delegate is made each time
    // its row scrolls into view)
    Q_INVOKABLE QString renderCached(const QString &markdown, int fontPixelSize) const;

    struct Segment {
        enum Kind { Prose, Code } kind = Prose;
        QString text; // prose markdown, or the code exactly as written (no fence, no final newline)
        QString lang; // the fence's language id (Highlight::languageId)
        bool closed = true; // a code block's closing fence has arrived
    };
    // Splits markdown at its fenced (``` and ~~~) and indented code blocks. An unterminated
    // fence runs to the end. While streaming, a last line that may still become a fence is
    // held back, so prose doesn't flip to code and back.
    static QList<Segment> split(const QString &markdown, bool streaming = false);

    // [{kind: "md", html}, {kind: "code", lang, label, code, closed, lines}], every role in every row.
    Q_INVOKABLE QVariantList segments(const QString &markdown, int fontPixelSize, bool streaming = false) const;
    // The code as highlighted rich text in the theme's colours (see Highlight::toHtml for
    // `lines`). Cached unless `keep` is false (a block still streaming), so a finished block is
    // highlighted once.
    Q_INVOKABLE QString highlight(const QString &code, const QString &lang, int lines = 0, bool keep = true) const;
    qsizetype cachedChars() const { return m_cacheChars; } // memory the caches hold, in QChars (tests)

    // The chats the app knows, id -> title. A chat's id in prose (t + 10 hex digits, as agents
    // write them) renders as a link to it showing its title (href "chat:<id>"). A change of
    // titles re-renders (changed()).
    void setChatTitles(const QHash<QString, QString> &titles);
    // Plain text (a todo, a one-line label) as StyledText: escaped, each known chat's id a
    // link to it showing its title (href "chat:<id>"; the Text's linkColor colours it), line
    // breaks and runs of spaces kept. Ids the app doesn't
    // know, and ids within a path, branch or file name, stay as written (as in render()).
    // QML binds on `revision` too, so new titles re-render.
    Q_INVOKABLE QString chatLinked(const QString &plain) const;
    // The same as plain text with titles in place of ids, for labels that are already one
    // tap target (no links in them).
    Q_INVOKABLE QString chatTitled(const QString &plain) const;

private:
    Theme *m_theme;
    Highlight::Palette m_palette;
    // rendered segments by a digest of what they were made from; cleared with the theme
    mutable QHash<QByteArray, QString> m_prose, m_code;
    mutable qsizetype m_cacheChars = 0;
    QHash<QString, QString> m_chatTitles;
    void linkChats(QTextDocument &doc, int px) const;
    QString cached(QHash<QByteArray, QString> &cache, std::initializer_list<QStringView> key, const std::function<QString()> &make,
                   bool keep) const;
    int m_revision = 0;
    void themeChanged();

signals:
    void changed();
};
