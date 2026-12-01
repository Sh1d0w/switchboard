#pragma once

#include <QColor>
#include <QList>
#include <QString>

class QTextDocument;

// A small, fast syntax highlighter for the code blocks agents write. One linear pass turns
// the code into tokens (kind, start, length) using per-language keyword sets and a few
// generic rules (strings, comments, numbers, calls, types and constants); unknown languages
// get the generic rules only. toHtml() turns the tokens into escaped rich text, one <p> per
// line; toDocument() builds the same straight into a QTextDocument. No regexes, no
// backtracking: the work is bounded by MaxChars, and lines longer than MaxLine are shown plain.
namespace Highlight {

enum Kind : quint8 {
    Plain,
    Keyword,
    Type,
    Function,
    String,
    Number,
    Constant,
    Comment,
    Variable,
    Property,
    Attribute,
    Tag,
    Meta,
    Heading,
    Inserted,
    Deleted,
    Hunk,
    Prompt,
    KindCount
};

struct Token {
    int start;
    int length;
    Kind kind;
    bool operator==(const Token &o) const { return start == o.start && length == o.length && kind == o.kind; }
};

// Text colour per kind, plus the diff line backgrounds. make() keeps every colour readable
// on the code surface by blending it toward the foreground until it has enough contrast.
struct Palette {
    QColor color[KindCount];
    QColor insertedBackground, deletedBackground;
    static Palette make(const QColor &background, const QColor &foreground, const QColor &muted, const QColor &red,
                        const QColor &green, const QColor &yellow, const QColor &orange, const QColor &blue,
                        const QColor &magenta, const QColor &cyan);
};

constexpr int MaxChars = 100000; // highlighted per block; the rest is shown plain
constexpr int MaxLine = 2000;    // a longer line is shown plain

// The language id for a fence's info string: "sh" → "bash", "ts" → "typescript",
// "{.python}" → "python". An unknown name comes back cleaned up; an empty one stays empty.
QString languageId(const QString &info);
bool isKnown(const QString &languageId);
// What a code block's header shows for a language id: "text" for none, "c++" for cpp.
QString label(const QString &languageId);
QList<Token> tokenize(const QString &code, const QString &language);
// Rich text for the code. lines > 0 renders only the first `lines` lines, lines < 0 only
// the last -lines (a streaming block's tail); 0 renders everything.
QString toHtml(const QString &code, const QString &language, const Palette &palette, int lines = 0);
// The same, written straight into a document (empty, or its content is added to): a block per
// line, character formats per token. No HTML to build or parse.
void toDocument(QTextDocument &doc, const QString &code, const QString &language, const Palette &palette, int lines = 0);
const char *kindName(Kind kind);

} // namespace Highlight
