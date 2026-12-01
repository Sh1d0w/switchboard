#pragma once

#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QString>
#include <QTextCharFormat>
#include <QTextDocumentFragment>
#include <QTextFormat>
#include <QVariantList>
#include <functional>

#include "highlighter.h"

class Theme;
class QTextDocument;
class QQuickTextDocument;

// Renders agent markdown (GitHub flavour) to styled rich text for QML Text/TextEdit:
// comfortable line height, paragraph and list spacing, heading sizes, tinted inline code,
// shaded code blocks, and theme colours. Qt's own MarkdownText has no styling hooks.
//
// An answer is shown as segments: prose (rendered here) and fenced code blocks, which QML
// shows as their own CodeBlock items with highlighted code. The transcript fills its text
// items with fill() and fillCode(): the rendered text is kept as a document and copied into
// the item's own, so a row made again as it scrolls back into view parses nothing (no HTML
// is written or read).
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

    // [{kind: "md", md, keep}, {kind: "code", lang, label, code, closed, lines}], every role in
    // every row. A prose segment's markdown is shown with fill(); keep is false for the one
    // still being written (not worth caching).
    Q_INVOKABLE QVariantList segments(const QString &markdown, int fontPixelSize, bool streaming = false) const;
    // Replaces a TextEdit's text (its textDocument; textFormat RichText, no `text` bound) with
    // render()'s, from a cached document unless `keep` is false. Returns a number that is new
    // with every fill: bind what reads the laid-out text (positionToRectangle) to it, as the
    // TextEdit's own signals come while the text is being replaced.
    Q_INVOKABLE int fill(QQuickTextDocument *target, const QString &markdown, int fontPixelSize, bool keep = true) const;
    // The same with highlight()'s code.
    Q_INVOKABLE int fillCode(QQuickTextDocument *target, const QString &code, const QString &lang, int lines = 0, bool keep = true) const;

    // A rendered text as fill() keeps it: the content, and its first block's formats (a
    // fragment carries every block's but the first's).
    struct Content {
        QTextDocumentFragment fragment;
        QTextBlockFormat block;
        QTextCharFormat blockChar;
        qsizetype size = 0; // a guess at the memory it holds, in QChars
    };
    // What fill() and fillCode() copy in, and the copying (for QTextDocuments in C++ and tests).
    Content proseDocument(const QString &markdown, int fontPixelSize, bool keep = true) const;
    Content codeDocument(const QString &code, const QString &lang, int lines = 0, bool keep = true) const;
    static void put(QTextDocument *doc, const Content &content);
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
    // rendered segments by a digest of what they were made from, as HTML (render, highlight)
    // and as documents (fill, fillCode); cleared with the theme
    mutable QHash<QByteArray, QString> m_prose, m_code;
    mutable QHash<QByteArray, Content> m_proseDocs, m_codeDocs;
    mutable int m_fills = 0;
    mutable qsizetype m_cacheChars = 0;
    QHash<QString, QString> m_chatTitles;
    void linkChats(QTextDocument &doc, int px) const;
    void clearCaches() const;
    template <typename T>
    T cached(QHash<QByteArray, T> &cache, std::initializer_list<QStringView> key, const std::function<T()> &make, bool keep) const;
    int m_revision = 0;
    void themeChanged();

signals:
    void changed();
};
