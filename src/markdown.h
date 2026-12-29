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
#include <QVariantMap>
#include <functional>

#include "highlighter.h"

class Theme;
class QTextDocument;
class QQuickTextDocument;

// Renders agent markdown (GitHub flavour) to styled rich text for QML Text/TextEdit:
// comfortable line height, paragraph and list spacing, heading sizes, tinted inline code,
// shaded code blocks, and theme colours. Qt's own MarkdownText has no styling hooks.
//
// An answer is shown as segments: prose (rendered here), fenced code blocks, which QML
// shows as their own CodeBlock items with highlighted code, and tables, shown as TableBlock
// items (one selectable text per table, columns sized here, scrolling sideways when wide). The transcript fills its text
// items with fill() and fillCode(): the rendered text is kept as a document and copied into
// the item's own, so a row made again as it scrolls back into view parses nothing (no HTML
// is written or read). A text shown whole (MarkdownText) is filled the same way.
class Markdown : public QObject {
    Q_OBJECT
    // Bumped after a theme change has refreshed the colours and dropped the caches. QML that
    // shows segments() or highlight() binds to this, not to the theme: bindings on the theme
    // are notified before this object hears of the change, and would get the old colours.
    Q_PROPERTY(int revision READ revision NOTIFY changed)
public:
    explicit Markdown(Theme *theme, QObject *parent = nullptr);
    int revision() const { return m_revision; }
    // noLinks: Operator's text (switchboard-core: docs/site/reference/operator.md, "Rendering
    // rules"): nothing in it leads out of the app. A link shows as plain text, its label then its
    // address in parentheses; an image as its alt text. A deep link (deepLink()) shows as its
    // label, plain, and a line of nothing but deep links goes (deepLinks() lists them, for
    // buttons under the text). In-app links stay: a known chat's id, a colour's swatch.
    Q_INVOKABLE QString render(const QString &markdown, int fontPixelSize, bool noLinks = false) const;
    // render(), kept: for finished text shown again and again (a delegate is made each time
    // its row scrolls into view)
    Q_INVOKABLE QString renderCached(const QString &markdown, int fontPixelSize, bool noLinks = false) const;
    // A switchboard: deep link's parts when it is one of the forms Operator may write, else {}:
    // {kind: settings|project|machine|chat|automation|draft, tab (settings), id, section
    // (project), text (draft), icon}. Only the form is checked: whether the project, chat,
    // machine or automation is there is the opener's (Backend::openDeepLink).
    static QVariantMap deepLink(const QString &href);
    // The deep links in Operator's markdown, in order, each once: [{href, label, icon}].
    Q_INVOKABLE QVariantList deepLinks(const QString &markdown) const;

    struct Segment {
        enum Kind { Prose, Code, Table } kind = Prose;
        // prose markdown, the code exactly as written (no fence, no final newline), or a
        // table's markdown (its rows, de-indented)
        QString text;
        QString lang; // the fence's language id (Highlight::languageId)
        bool closed = true; // a code block's closing fence has arrived
        int level = 0; // a table's list depth (the list items it sits in)
    };
    // Splits markdown at its fenced (``` and ~~~) and indented code blocks, and its tables (a
    // header row, a delimiter row with as many cells, then rows up to a blank line or a line
    // with no pipe; in a list item too). An unterminated fence runs to the end. While
    // streaming, a last line that may still become a fence or a table is held back, so prose
    // doesn't flip to code or a table and back.
    static QList<Segment> split(const QString &markdown, bool streaming = false);

    // [{kind: "md", md, keep}, {kind: "code", lang, label, code, closed, lines},
    //  {kind: "table", md, keep, indent}], every role in every row (indent: a table's left
    // inset in pixels, as deep as the list it is in). A prose segment's markdown is shown with fill(); keep is false for the one
    // still being written (not worth caching).
    Q_INVOKABLE QVariantList segments(const QString &markdown, int fontPixelSize, bool streaming = false) const;
    // Replaces a TextEdit's text (its textDocument; textFormat RichText, no `text` bound) with
    // render()'s, from a cached document unless `keep` is false; one that already shows the same
    // is left as it is. Returns a number that is new
    // with every fill: bind what reads the laid-out text (positionToRectangle) to it, as the
    // TextEdit's own signals come while the text is being replaced.
    Q_INVOKABLE int fill(QQuickTextDocument *target, const QString &markdown, int fontPixelSize, bool keep = true, bool noLinks = false) const;
    // A table segment's text: the table alone, no grid (TableBlock draws the header band and
    // the row lines), cells padded, columns sized for `width` (see tableDocument). Returns as
    // fill() does.
    Q_INVOKABLE int fillTable(QQuickTextDocument *target, const QString &markdown, int fontPixelSize, int width, bool keep = true, bool noLinks = false) const;
    // A filled table's layout, in the document's coordinates: {width, rows: [each row's top,
    // then the table's bottom], end: the position after its last cell}. Empty without a table.
    Q_INVOKABLE QVariantMap tableLayout(QQuickTextDocument *target) const;
    // The same with highlight()'s code.
    Q_INVOKABLE int fillCode(QQuickTextDocument *target, const QString &code, const QString &lang, int lines = 0, bool keep = true) const;
    // How tall a filled text's first `lines` lines are as they are laid out (wrapped ones
    // counted), in the document's coordinates: where the next line starts, or the whole text's
    // height when it has no more.
    Q_INVOKABLE qreal linesHeight(QQuickTextDocument *target, int lines) const;

    // A rendered text as fill() keeps it: the content, and its first block's formats (a
    // fragment carries every block's but the first's).
    struct Content {
        QTextDocumentFragment fragment;
        QTextBlockFormat block;
        QTextCharFormat blockChar;
        qsizetype size = 0; // a guess at the memory it holds, in QChars
        QByteArray digest; // prose: of the HTML it was made from
    };
    // What fill() and fillCode() copy in, and the copying (for QTextDocuments in C++ and tests).
    Content proseDocument(const QString &markdown, int fontPixelSize, bool keep = true, bool noLinks = false) const;
    Content codeDocument(const QString &code, const QString &lang, int lines = 0, bool keep = true) const;
    // A table's: each column as wide as its widest line when they all fit `width`; else
    // narrower columns wrap their text, none below about 15 characters (or its longest word)
    // unless it is shorter; when even that is too wide, columns take their width up to about
    // 26 characters and the table scrolls. Column alignment from the delimiter row; numbers
    // in right-aligned columns use tabular figures.
    Content tableDocument(const QString &markdown, int fontPixelSize, int width, bool keep = true, bool noLinks = false) const;
    static constexpr int tableCellPadX = 12, tableCellPadY = 7; // a cell's padding, in pixels
    static constexpr int listIndent = 40; // a list level's indent in prose (QTextDocument's)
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
    // chatLinked, with the artifact links in it ([Title](artifact:<id>)) as links too, named
    // from artifacts (Mentions::linkName).
    Q_INVOKABLE QString linked(const QString &plain, const QVariantList &artifacts) const;
    // chatLinked's text as plain text with titles in place of ids, for labels that are already one
    // tap target (no links in them).
    Q_INVOKABLE QString chatTitled(const QString &plain) const;

private:
    Theme *m_theme;
    Highlight::Palette m_palette;
    // rendered segments by a digest of what they were made from, as HTML (render, highlight)
    // and as documents (fill, fillCode); cleared with the theme
    mutable QHash<QByteArray, QString> m_prose, m_code;
    mutable QHash<QByteArray, Content> m_proseDocs, m_codeDocs, m_tableDocs;
    mutable int m_fills = 0;
    mutable qsizetype m_cacheChars = 0;
    QHash<QString, QString> m_chatTitles;
    void linkChats(QTextDocument &doc, int px) const;
    void colorSwatches(QTextDocument &doc, int px) const;
    void clearCaches() const;
    template <typename T>
    T cached(QHash<QByteArray, T> &cache, std::initializer_list<QStringView> key, const std::function<T()> &make, bool keep) const;
    int m_revision = 0;
    void themeChanged();

signals:
    void changed();
};
