#include "highlighter.h"

#include <QHash>
#include <QLocale>
#include <QSet>
#include <QStringList>
#include <QTextCursor>
#include <QTextDocument>
#include <cmath>

namespace Highlight {
namespace {

// How a language is scanned. Most are C-like streams of tokens (Generic); the rest are
// read line by line (diff, markdown, YAML, TOML, ini/env, a console transcript) or have
// their own few rules (shell words and commands, markup tags).
enum Mode : quint8 { None, Generic, Shell, Console, Docker, Diff, Markup, Markdown, Yaml, Toml, Ini, Json };

struct Lang {
    QString id;
    Mode mode = Generic;
    QSet<QString> keywords, types, constants;
    QString lineComment = QStringLiteral("//");
    QString blockOpen = QStringLiteral("/*"), blockClose = QStringLiteral("*/");
    QString quotes = QStringLiteral("\"'"); // strings that end at the line's end
    QString multiQuotes;                    // strings that may span lines (JS templates, Go raw)
    bool tripleQuotes = false;              // """ and ''' (Python, Kotlin and Java text blocks)
    bool caseInsensitive = false;           // SQL, Dockerfile instructions
    bool capsAreTypes = false;              // Capitalised names are types (Java, Rust, TS…)
    bool dollarIdent = false;               // $ is an identifier character (JS)
    bool annotations = false;               // @Decorator
    bool preprocessor = false;              // #include (C, C++)
    bool rust = false;                      // 'lifetimes, macro!(), #[attr], r#"raw"#
    bool keyColon = false;                  // `name:` is a property (QML)
    bool stringPrefixes = false;            // f"…", r'…', b"…", u8"…"
    bool doubledQuote = false;              // 'it''s' (SQL)
    bool requireClose = false;              // a quote without its closing one on the line is not a string
};

QSet<QString> words(const char *list) {
    QSet<QString> out;
    for (const QString &w : QString::fromLatin1(list).split(u' ', Qt::SkipEmptyParts))
        out.insert(w);
    return out;
}

const char *const jsKeywords =
    "async await break case catch class const continue debugger default delete do else export extends finally for "
    "from function get if import in instanceof let new of return set static super switch this throw try typeof var "
    "void while with yield as";

QHash<QString, Lang> buildLanguages() {
    QHash<QString, Lang> all;
    auto add = [&all](Lang l) { all.insert(l.id, l); };

    Lang go;
    go.id = "go";
    go.keywords = words("break case chan const continue default defer else fallthrough for func go goto if import "
                        "interface map package range return select struct switch type var");
    go.types = words("bool byte complex64 complex128 error float32 float64 int int8 int16 int32 int64 rune string "
                     "uint uint8 uint16 uint32 uint64 uintptr any comparable");
    go.constants = words("true false nil iota");
    go.multiQuotes = "`";
    add(go);

    Lang js;
    js.id = "javascript";
    js.keywords = words(jsKeywords);
    js.constants = words("true false null undefined NaN Infinity");
    js.multiQuotes = "`";
    js.capsAreTypes = js.dollarIdent = js.annotations = true;
    add(js);

    Lang ts = js;
    ts.id = "typescript";
    ts.keywords += words("type interface enum implements private protected public readonly declare namespace module "
                         "abstract keyof infer is satisfies override unique asserts");
    ts.types = words("string number boolean any unknown never void object symbol bigint");
    add(ts);

    Lang json;
    json.id = "json";
    json.mode = Json;
    json.constants = words("true false null");
    json.quotes = "\"";
    add(json);

    Lang py;
    py.id = "python";
    py.keywords = words("and as assert async await break class continue def del elif else except finally for from "
                        "global if import in is lambda nonlocal not or pass raise return try while with yield match "
                        "case self cls");
    py.constants = words("True False None NotImplemented Ellipsis __name__ __main__");
    py.types = words("int float str bool list dict set tuple bytes bytearray object type complex frozenset");
    py.lineComment = "#";
    py.blockOpen = py.blockClose = QString();
    py.tripleQuotes = py.capsAreTypes = py.annotations = py.stringPrefixes = true;
    add(py);

    Lang yaml;
    yaml.id = "yaml";
    yaml.mode = Yaml;
    add(yaml);

    Lang toml;
    toml.id = "toml";
    toml.mode = Toml;
    add(toml);

    Lang ini;
    ini.id = "ini";
    ini.mode = Ini;
    add(ini);

    Lang sh;
    sh.id = "bash";
    sh.mode = Shell;
    sh.keywords = words("if then else elif fi for while until do done case esac in function return local export "
                        "readonly declare typeset unset shift exit break continue select trap eval source alias");
    sh.lineComment = "#";
    add(sh);

    Lang console = sh;
    console.id = "console";
    console.mode = Console;
    add(console);

    Lang docker = sh;
    docker.id = "dockerfile";
    docker.mode = Docker;
    add(docker);

    Lang sql;
    sql.id = "sql";
    sql.caseInsensitive = sql.doubledQuote = true;
    sql.lineComment = "--";
    sql.quotes = "'\"`";
    sql.keywords = words(
        "select from where and or not insert into values update set delete create table drop alter add column "
        "index unique primary key foreign references on join left right inner outer full cross natural group by "
        "order having limit offset as distinct union all exists in is like ilike between case when then else end "
        "begin commit rollback transaction view database schema if returning with recursive default constraint "
        "check cascade grant revoke asc desc using explain analyze vacuum trigger function procedure language "
        "replace conflict do nothing over partition window filter lateral fetch next rows only temporary temp");
    sql.types = words("int integer bigint smallint tinyint serial bigserial text varchar char character boolean "
                      "bool date time timestamp timestamptz interval numeric decimal real float double precision "
                      "json jsonb uuid blob bytea money inet");
    sql.constants = words("true false null");
    add(sql);

    Lang c;
    c.id = "c";
    c.keywords = words("auto break case const continue default do else enum extern for goto if inline register "
                       "restrict return sizeof static struct switch typedef union volatile while _Bool _Atomic "
                       "_Static_assert _Generic _Noreturn alignas alignof");
    c.types = words("void char short int long float double signed unsigned bool size_t ssize_t ptrdiff_t intptr_t "
                    "uintptr_t int8_t int16_t int32_t int64_t uint8_t uint16_t uint32_t uint64_t FILE wchar_t");
    c.constants = words("NULL true false");
    c.preprocessor = c.stringPrefixes = true;
    add(c);

    Lang cpp = c;
    cpp.id = "cpp";
    cpp.keywords += words("class namespace template typename public private protected virtual override final "
                          "explicit friend operator this new delete try catch throw using constexpr consteval "
                          "constinit noexcept decltype mutable static_cast dynamic_cast reinterpret_cast const_cast "
                          "co_await co_return co_yield concept requires export import module emit signals slots");
    cpp.types += words("auto char8_t char16_t char32_t");
    cpp.constants += words("nullptr");
    cpp.capsAreTypes = true;
    add(cpp);

    Lang qml;
    qml.id = "qml";
    qml.keywords = words("import as property signal readonly required alias default function var let const if else "
                         "for while do return switch case break continue new this typeof in of pragma component "
                         "enum");
    qml.constants = words("true false null undefined");
    qml.multiQuotes = "`";
    qml.capsAreTypes = qml.keyColon = true;
    add(qml);

    Lang md;
    md.id = "markdown";
    md.mode = Markdown;
    add(md);

    Lang diff;
    diff.id = "diff";
    diff.mode = Diff;
    add(diff);

    Lang html;
    html.id = "html";
    html.mode = Markup;
    add(html);

    Lang rust;
    rust.id = "rust";
    rust.keywords = words("as async await break const continue crate dyn else enum extern fn for if impl in let loop "
                          "match mod move mut pub ref return self Self static struct super trait type unsafe use "
                          "where while macro_rules");
    rust.types = words("i8 i16 i32 i64 i128 isize u8 u16 u32 u64 u128 usize f32 f64 bool char str");
    rust.constants = words("true false None Some Ok Err");
    rust.quotes = "\"";
    rust.capsAreTypes = rust.rust = rust.stringPrefixes = true;
    add(rust);

    Lang java;
    java.id = "java";
    java.keywords = words("abstract assert break case catch class continue default do else enum extends final "
                          "finally for if implements import instanceof interface native new package private "
                          "protected public return static strictfp super switch synchronized this throw throws "
                          "transient try volatile while var record sealed permits yield");
    java.types = words("boolean byte char double float int long short void");
    java.constants = words("true false null");
    java.capsAreTypes = java.annotations = java.tripleQuotes = true;
    add(java);

    Lang kotlin;
    kotlin.id = "kotlin";
    kotlin.keywords = words(
        "as break class continue do else for fun if in interface is object package return super this throw try "
        "typealias typeof val var when while by catch constructor finally get import init set where actual "
        "abstract annotation companion const crossinline data enum expect external final infix inline inner "
        "internal lateinit noinline open operator out override private protected public reified sealed suspend "
        "tailrec vararg");
    kotlin.constants = words("true false null");
    kotlin.capsAreTypes = kotlin.annotations = kotlin.tripleQuotes = true;
    add(kotlin);

    // Plain text, program output and logs: nothing to colour (and a fence without a language).
    Lang text;
    text.id = "text";
    text.mode = None;
    add(text);

    // Generic rules only, for languages without their own set: strings closed on their line,
    // // and /* */ comments, numbers, calls and constants. (# is too often not a comment.)
    Lang generic;
    generic.id = "*";
    generic.constants = words("true false null nil None True False undefined");
    generic.quotes = "\"'`";
    generic.requireClose = true;
    add(generic);
    return all;
}

const QHash<QString, Lang> &languages() {
    static const QHash<QString, Lang> all = buildLanguages();
    return all;
}

const QHash<QString, QString> &aliases() {
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> m;
        auto alias = [&m](const char *id, const char *names) {
            for (const QString &n : QString::fromLatin1(names).split(u' ', Qt::SkipEmptyParts))
                m.insert(n, QString::fromLatin1(id));
        };
        alias("bash", "bash sh shell zsh ksh ash dash shellscript fish");
        alias("console", "console terminal shell-session sh-session shellsession bash-session session");
        alias("go", "go golang");
        alias("javascript", "javascript js jsx mjs cjs node");
        alias("typescript", "typescript ts tsx mts cts");
        alias("json", "json jsonc json5 jsonl ndjson geojson");
        alias("python", "python py python3 py3 ipython pycon gyp");
        alias("yaml", "yaml yml");
        alias("toml", "toml");
        alias("dockerfile", "dockerfile docker containerfile");
        alias("sql", "sql postgres postgresql psql pgsql mysql sqlite sqlite3 plsql tsql mariadb");
        alias("c", "c h");
        alias("cpp", "cpp c++ cc cxx hpp hxx hh h++ ino cuda cu");
        alias("qml", "qml qmljs");
        alias("markdown", "markdown md mdx mkd");
        alias("diff", "diff patch udiff git-diff gitdiff");
        alias("ini", "ini cfg conf config properties env dotenv editorconfig gitconfig desktop service systemd");
        alias("html", "html htm xhtml xml svg plist xaml rss atom xsl xslt vue svelte");
        alias("rust", "rust rs");
        alias("java", "java");
        alias("kotlin", "kotlin kt kts");
        alias("text", "text txt plain plaintext output log logs none nohighlight raw");
        return m;
    }();
    return map;
}

inline bool isIdentStart(QChar c, bool dollar) {
    return c.isLetter() || c == u'_' || (dollar && c == u'$');
}
inline bool isIdentChar(QChar c, bool dollar) {
    return c.isLetterOrNumber() || c == u'_' || (dollar && c == u'$');
}
inline bool isBlank(QChar c) { return c == u' ' || c == u'\t' || c == u'\r'; }

// One pass over the code. Positions only move forward, so the work is linear in the size of
// the code (capped at MaxChars).
class Scanner {
public:
    Scanner(const QString &code, const Lang &lang)
        : s(code), p(code.constData()), lang(lang), limit(int(qMin<qsizetype>(code.size(), MaxChars))) {}

    QList<Token> run() {
        if (lang.mode == None)
            return out;
        int i = 0;
        end = limit;
        while (i < limit) {
            // the start of a line: very long lines are left plain, and line modes take over
            int le = lineEnd(i);
            if (le - i > MaxLine) {
                i = le + 1;
                resetLine();
                continue;
            }
            switch (lang.mode) {
            case Diff: diffLine(i, le); i = le + 1; continue;
            case Markdown: markdownLine(i, le); i = le + 1; continue;
            case Yaml: yamlLine(i, le); i = le + 1; continue;
            case Toml: i = keyValueLine(i, le, true); continue;
            case Ini: i = keyValueLine(i, le, false); continue;
            case Console: consoleLine(i, le); i = le + 1; continue;
            default: break;
            }
            i = streamLine(i, le);
        }
        return out;
    }

private:
    const QString &s;
    const QChar *p;
    const Lang &lang;
    const int limit;
    int end = 0; // where a multi-line construct may run to
    QList<Token> out;

    // C-like state
    bool pendingType = false, pendingFunction = false;
    // shell state
    bool commandPosition = true, continued = false, fromLine = false, declaring = false;
    // markup state
    bool inTag = false;
    // markdown and YAML state
    bool inFence = false;
    int blockScalarIndent = -1;

    // The line being scanned: found once per line, so tokens never rescan it.
    int lineStartAt = 0, lineEndAt = 0, lineFirstAt = 0;
    void setLine(int start, int stop) {
        lineStartAt = start;
        lineEndAt = stop;
        lineFirstAt = skipBlanks(start, stop);
    }
    int lineEnd(int i) const {
        while (i < limit && p[i] != u'\n')
            ++i;
        return i;
    }
    void add(int start, int stop, Kind kind) {
        stop = qMin(stop, limit);
        if (stop <= start || kind == Plain)
            return;
        if (!out.isEmpty() && out.last().kind == kind && out.last().start + out.last().length == start)
            out.last().length += stop - start; // merge neighbours of the same kind
        else
            out.append({start, stop - start, kind});
    }
    bool at(int i, const QString &needle) const {
        if (needle.isEmpty() || i + needle.size() > limit)
            return false;
        return QStringView(p + i, needle.size()) == needle;
    }
    int find(int from, const QString &needle) const { // index after the needle, or `end`
        for (int i = from; i + needle.size() <= end; ++i)
            if (p[i] == needle[0] && QStringView(p + i, needle.size()) == needle)
                return i + needle.size();
        return end;
    }
    int skipBlanks(int i, int le) const {
        while (i < le && isBlank(p[i]))
            ++i;
        return i;
    }
    int nextNonBlank(int i) const { // across spaces only (not lines)
        while (i < limit && isBlank(p[i]))
            ++i;
        return i;
    }
    void resetLine() {
        pendingType = pendingFunction = false;
        commandPosition = true;
        continued = false;
        inTag = false;
    }

    // A string from p[i] (the quote). Unterminated single-line strings end at the line's end.
    mutable bool closedString = false; // whether the last stringEnd() found its closing quote
    int stringEnd(int i, QChar quote, bool multiline, bool escapes = true) const {
        closedString = false;
        int j = i + 1;
        while (j < end) {
            const QChar c = p[j];
            if (c == u'\\' && escapes) {
                j += (j + 1 < end && p[j + 1] == u'\n' && !multiline) ? 1 : 2;
                continue;
            }
            if (c == quote) {
                if (lang.doubledQuote && j + 1 < end && p[j + 1] == quote) {
                    j += 2;
                    continue;
                }
                closedString = true;
                return j + 1;
            }
            if (c == u'\n' && !multiline)
                return j;
            ++j;
        }
        return end;
    }
    int tripleEnd(int i, QChar quote) const {
        const QString close(3, quote);
        int j = i + 3;
        while (j < end) {
            if (p[j] == u'\\') {
                j += 2;
                continue;
            }
            if (p[j] == quote && at(j, close))
                return j + 3;
            ++j;
        }
        return end;
    }
    int numberEnd(int i) const {
        int j = i;
        if (p[j] == u'0' && j + 1 < limit && QString("xXbBoO").contains(p[j + 1])) {
            j += 2;
            while (j < limit && (p[j].isLetterOrNumber() || p[j] == u'_'))
                ++j;
            return j;
        }
        while (j < limit && (p[j].isDigit() || p[j] == u'_'))
            ++j;
        if (j + 1 < limit && p[j] == u'.' && p[j + 1].isDigit()) {
            ++j;
            while (j < limit && (p[j].isDigit() || p[j] == u'_'))
                ++j;
        }
        if (j < limit && (p[j] == u'e' || p[j] == u'E')) {
            int k = j + 1;
            if (k < limit && (p[k] == u'+' || p[k] == u'-'))
                ++k;
            if (k < limit && p[k].isDigit()) {
                j = k;
                while (j < limit && p[j].isDigit())
                    ++j;
            }
        }
        while (j < limit && (p[j].isLetterOrNumber() || p[j] == u'_')) // suffixes: 10u, 1.5f, 3i64, 100n
            ++j;
        return j;
    }
    static bool allCaps(QStringView w) {
        bool letter = false;
        for (QChar c : w) {
            if (c.isLower())
                return false;
            letter |= c.isLetter();
        }
        return letter && w.size() >= 2;
    }
    bool hasWord(const QSet<QString> &set, QStringView w) const {
        return !set.isEmpty() && set.contains(lang.caseInsensitive ? w.toString().toLower() : w.toString());
    }

    // ---- C-like streams (also JSON, shell, Dockerfile and markup) ----

    // Scans tokens until the end of the current line; returns the position after its '\n'
    // (or further, when a comment or string runs over several lines).
    int streamLine(int i, int le) {
        // (le: the end of this line, found by run())
        setLine(i, le);
        if (lang.mode == Shell || lang.mode == Docker) {
            commandPosition = !continued;
            fromLine = declaring = false;
            if (lang.mode == Docker && !continued) {
                const int w = skipBlanks(i, le);
                if (w < le && p[w] == u'#') {
                    add(w, le, Comment);
                    return le + 1;
                }
                int e = w;
                while (e < le && p[e].isLetter())
                    ++e;
                static const QSet<QString> instructions =
                    words("from run cmd label maintainer expose env add copy entrypoint volume user workdir arg "
                          "onbuild stopsignal healthcheck shell");
                const QString word = QStringView(p + w, e - w).toString().toLower();
                if (instructions.contains(word)) {
                    add(w, e, Keyword);
                    commandPosition = word == "run" || word == "cmd" || word == "entrypoint" || word == "onbuild";
                    fromLine = word == "from";
                    i = e;
                } else {
                    commandPosition = false;
                }
            }
            continued = false;
        }
        while (i < limit) {
            const QChar c = p[i];
            if (c == u'\n')
                return i + 1;
            if (isBlank(c)) {
                ++i;
                continue;
            }
            const int next = (lang.mode == Shell || lang.mode == Docker) ? shellToken(i)
                           : lang.mode == Markup                       ? markupToken(i)
                                                                       : genericToken(i);
            i = qMax(next, i + 1);
            if (i > lineEndAt) { // a token ran over lines: carry on in the line it ended on
                int ls = i; // back over the token's own text, so this stays linear
                while (ls > 0 && p[ls - 1] != u'\n')
                    --ls;
                const int e = lineEnd(i);
                if (e - ls > MaxLine) { // ...unless that line is very long: its rest stays plain
                    resetLine();
                    return e + 1;
                }
                setLine(ls, e);
            }
        }
        return i;
    }

    int genericToken(int i) {
        const int le = lineEndAt;
        const QChar c = p[i];
        // comments
        if (!lang.blockOpen.isEmpty() && at(i, lang.blockOpen)) {
            const int e = find(i + lang.blockOpen.size(), lang.blockClose);
            add(i, e, Comment);
            return e;
        }
        if (!lang.lineComment.isEmpty() && at(i, lang.lineComment)) {
            add(i, le, Comment);
            return le;
        }
        // #include and friends; Rust's #[attributes]
        if (c == u'#' && lang.preprocessor && i == lineFirstAt) {
            int e = skipBlanks(i + 1, le);
            const int w = e;
            while (e < le && p[e].isLetter())
                ++e;
            add(i, e, Meta);
            const QStringView directive(p + w, e - w);
            if (directive == u"include" || directive == u"import") {
                const int a = skipBlanks(e, le);
                if (a < le && p[a] == u'<') {
                    int b = a;
                    while (b < le && p[b] != u'>')
                        ++b;
                    add(a, qMin(b + 1, le), String);
                    return qMin(b + 1, le);
                }
            }
            return e;
        }
        if (c == u'#' && lang.rust && i + 1 < le && (p[i + 1] == u'[' || (p[i + 1] == u'!' && i + 2 < le && p[i + 2] == u'['))) {
            int e = i;
            while (e < le && p[e] != u']')
                ++e;
            add(i, qMin(e + 1, le), Meta);
            return qMin(e + 1, le);
        }
        if (c == u'@' && lang.annotations && i + 1 < limit && isIdentStart(p[i + 1], false)) {
            int e = i + 1;
            while (e < limit && (isIdentChar(p[e], false) || p[e] == u'.'))
                ++e;
            add(i, e, Meta);
            return e;
        }
        // strings
        if (lang.tripleQuotes && (at(i, "\"\"\"") || at(i, "'''"))) {
            const int e = tripleEnd(i, c);
            add(i, e, String);
            return e;
        }
        if (lang.rust && c == u'\'') { // a lifetime ('a) or a char ('a', '\n')
            if (i + 2 < limit && isIdentStart(p[i + 1], false) && p[i + 2] != u'\'') {
                int e = i + 1;
                while (e < limit && isIdentChar(p[e], false))
                    ++e;
                add(i, e, Type);
                return e;
            }
            const int e = stringEnd(i, c, false);
            add(i, e, String);
            return e;
        }
        if (lang.quotes.contains(c) || lang.multiQuotes.contains(c)) {
            const int e = stringEnd(i, c, lang.multiQuotes.contains(c));
            if (lang.requireClose && !closedString) // unknown languages: a lone ' or " is just a character
                return i + 1;
            const int after = nextNonBlank(e);
            const bool key = lang.mode == Json && after < limit && p[after] == u':';
            add(i, e, key ? Property : String);
            pendingType = pendingFunction = false;
            return e;
        }
        // numbers
        if (c.isDigit() || (c == u'.' && i + 1 < limit && p[i + 1].isDigit())) {
            const int e = numberEnd(i);
            add(i, e, Number);
            return e;
        }
        // names
        if (isIdentStart(c, lang.dollarIdent)) {
            int e = i + 1;
            while (e < limit && isIdentChar(p[e], lang.dollarIdent))
                ++e;
            const QStringView w(p + i, e - i);
            if (lang.stringPrefixes && w.size() <= 2 && e < limit && (p[e] == u'"' || (p[e] == u'\'' && !lang.rust))) {
                bool prefix = true;
                for (QChar ch : w)
                    prefix &= QStringLiteral("rRbBfFuUL8").contains(ch);
                if (prefix) {
                    if (lang.tripleQuotes && at(e, QString(3, p[e]))) {
                        const int t = tripleEnd(e, p[e]);
                        add(i, t, String);
                        return t;
                    }
                    const bool raw = w.contains(u'r') || w.contains(u'R');
                    const int t = stringEnd(e, p[e], false, !raw);
                    add(i, t, String);
                    return t;
                }
            }
            if (lang.rust && (w == u"r" || w == u"br") && e < limit && p[e] == u'#') { // r#"raw"#
                int hashes = 0;
                while (e + hashes < limit && p[e + hashes] == u'#')
                    ++hashes;
                if (e + hashes < limit && p[e + hashes] == u'"') {
                    const int t = find(e + hashes + 1, QStringLiteral("\"") + QString(hashes, u'#'));
                    add(i, t, String);
                    return t;
                }
            }
            add(i, e, classify(w, e));
            return e;
        }
        pendingType = pendingFunction = false;
        return i + 1;
    }

    Kind classify(QStringView w, int e) {
        const bool declaresType = pendingType, declaresFunction = pendingFunction;
        pendingType = pendingFunction = false;
        if (hasWord(lang.keywords, w)) {
            static const QSet<QString> typeWords =
                words("class struct interface enum trait type union impl extends implements object record new "
                      "typealias namespace");
            static const QSet<QString> functionWords = words("def fn func fun function");
            const QString k = w.toString();
            pendingType = typeWords.contains(k);
            pendingFunction = functionWords.contains(k);
            return Keyword;
        }
        if (hasWord(lang.constants, w))
            return Constant;
        if (hasWord(lang.types, w))
            return Type;
        if (declaresType)
            return Type;
        const int after = nextNonBlank(e);
        if (lang.rust && after < limit && p[after] == u'!' && after + 1 < limit
            && QStringLiteral("([{").contains(p[after + 1]))
            return Function;
        if (declaresFunction || (after < limit && p[after] == u'('))
            return Function;
        if (lang.keyColon && after < limit && p[after] == u':' && !(after + 1 < limit && p[after + 1] == u':'))
            return Property;
        if (allCaps(w))
            return Constant;
        if (lang.capsAreTypes && w.front().isUpper())
            return Type;
        return Plain;
    }

    // ---- shell ----

    static bool shellMeta(QChar c) {
        return c == u'|' || c == u'&' || c == u';' || c == u'(' || c == u')' || c == u'<' || c == u'>'
            || c == u'\'' || c == u'"' || c == u'$' || c == u'`' || c == u'\n' || isBlank(c);
    }

    int shellToken(int i) {
        const int le = lineEndAt;
        const QChar c = p[i];
        const bool wordStart = i == lineStartAt || isBlank(p[i - 1]) || QStringLiteral(";|&(").contains(p[i - 1]);
        if (c == u'#' && wordStart) {
            add(i, le, Comment);
            return le;
        }
        if (c == u'\'' || c == u'"') {
            const int e = stringEnd(i, c, true, c == u'"');
            add(i, e, String);
            if (i == 0 || p[i - 1] != u'=') // FOO="x" make: still before the command
                commandPosition = false;
            return e;
        }
        if (c == u'$') {
            if (i + 1 < le && p[i + 1] == u'{') {
                int e = i + 2;
                while (e < le && p[e] != u'}')
                    ++e;
                add(i, qMin(e + 1, le), Variable);
                return qMin(e + 1, le);
            }
            if (i + 1 < limit && p[i + 1] == u'(') {
                add(i, i + 2, Variable);
                commandPosition = true;
                return i + 2;
            }
            if (i + 1 < limit && isIdentStart(p[i + 1], false)) {
                int e = i + 1;
                while (e < limit && isIdentChar(p[e], false))
                    ++e;
                add(i, e, Variable);
                return e;
            }
            if (i + 1 < limit && (p[i + 1].isDigit() || QStringLiteral("@*#?$!-").contains(p[i + 1]))) {
                add(i, i + 2, Variable);
                return i + 2;
            }
            return i + 1;
        }
        if (c == u'\\' && i + 1 < limit && p[i + 1] == u'\n') {
            continued = true;
            return i + 1;
        }
        if (c == u'|' || c == u'&' || c == u';' || c == u'(' || c == u'`' || c == u'{') {
            commandPosition = true;
            declaring = false;
            return i + 1;
        }
        if (c == u')' || c == u'}' || c == u'<' || c == u'>') {
            commandPosition = false;
            return i + 1;
        }
        // a word
        int e = i;
        while (e < limit && !shellMeta(p[e]) && !(p[e] == u'\\' && e + 1 < limit && p[e + 1] == u'\n'))
            ++e;
        if (e == i)
            return i + 1;
        const QStringView w(p + i, e - i);
        if (lang.mode == Docker && fromLine && (w.compare(u"as", Qt::CaseInsensitive) == 0)) {
            add(i, e, Keyword);
            return e;
        }
        if (c == u'-' && !commandPosition) { // a flag: --name or -x, up to its =value
            int f = i;
            while (f < e && p[f] != u'=')
                ++f;
            add(i, f, Attribute);
            return f;
        }
        if (hasWord(lang.keywords, w)) {
            add(i, e, Keyword);
            static const QSet<QString> leadIntoCommand = words("if then else elif do while until ! time");
            static const QSet<QString> declare = words("export local declare readonly typeset unset");
            const QString k = w.toString();
            commandPosition = leadIntoCommand.contains(k);
            declaring = declare.contains(k);
            return e;
        }
        if (declaring && isIdentStart(c, false)) { // export NAME=value, local name
            int n = i;
            while (n < e && isIdentChar(p[n], false))
                ++n;
            add(i, n, Variable);
            return e; // the value's bare part stays plain (a quoted or $ part is its own token)
        }
        if (commandPosition) {
            int eq = i;
            while (eq < e && isIdentChar(p[eq], false))
                ++eq;
            if (eq > i && eq < e && p[eq] == u'=' && isIdentStart(c, false)) { // NAME=value before a command
                add(i, eq, Variable);
                return e; // the value's bare part stays plain; the command comes next
            }
            add(i, e, Function);
            static const QSet<QString> prefixes = words("sudo doas env exec nohup command builtin nice time xargs");
            commandPosition = prefixes.contains(w.toString());
            return e;
        }
        bool number = true;
        for (QChar ch : w)
            number &= ch.isDigit() || ch == u'.';
        if (number && w.front().isDigit())
            add(i, e, Number);
        return e;
    }

    // ---- a console transcript: prompts, the commands after them, and plain output ----

    void consoleLine(int i, int le) {
        int e = skipBlanks(i, le);
        int prompt = -1;
        if (e + 1 < le && QStringLiteral("$#%>").contains(p[e]) && p[e + 1] == u' ')
            prompt = e + 1;
        else { // user@host:~/dir$ ...
            int k = e;
            while (k < le && !isBlank(p[k]))
                ++k;
            if (k > e + 1 && k < le && QStringLiteral("$#%>").contains(p[k - 1])) {
                const QStringView head(p + e, k - e);
                if (head.contains(u'@') || head.contains(u':') || head.startsWith(u"PS"))
                    prompt = k;
            }
        }
        if (prompt < 0)
            return; // output stays plain
        add(i, prompt, Prompt);
        commandPosition = true;
        continued = declaring = false;
        const int saved = end;
        end = le; // a command's strings end with its line
        setLine(prompt, le);
        int k = prompt;
        while (k < le) {
            if (isBlank(p[k])) {
                ++k;
                continue;
            }
            k = qMax(shellToken(k), k + 1);
        }
        end = saved;
    }

    // ---- markup (HTML, XML, SVG) ----

    int markupToken(int i) {
        const QChar c = p[i];
        if (inTag) {
            if (c == u'>' || (c == u'/' && i + 1 < limit && p[i + 1] == u'>')) {
                const int e = c == u'>' ? i + 1 : i + 2;
                add(i, e, Tag);
                inTag = false;
                return e;
            }
            if (c == u'"' || c == u'\'') {
                const int e = stringEnd(i, c, true, false);
                add(i, e, String);
                return e;
            }
            if (c == u'=') {
                const int v = i + 1;
                if (v < limit && !isBlank(p[v]) && p[v] != u'"' && p[v] != u'\'' && p[v] != u'>') {
                    int e = v;
                    while (e < limit && !isBlank(p[e]) && p[e] != u'>' && p[e] != u'\n')
                        ++e;
                    add(v, e, String);
                    return e;
                }
                return i + 1;
            }
            int e = i;
            while (e < limit && !isBlank(p[e]) && p[e] != u'=' && p[e] != u'>' && p[e] != u'\n'
                   && !(p[e] == u'/' && e + 1 < limit && p[e + 1] == u'>'))
                ++e;
            add(i, e, Attribute);
            return qMax(e, i + 1);
        }
        if (at(i, "<!--")) {
            const int e = find(i + 4, "-->");
            add(i, e, Comment);
            return e;
        }
        if (at(i, "<![CDATA[")) {
            const int e = find(i + 9, "]]>");
            add(i, e, String);
            return e;
        }
        if (c == u'<' && i + 1 < limit && (p[i + 1] == u'!' || p[i + 1] == u'?')) {
            const int e = find(i + 2, ">");
            add(i, e, Meta);
            return e;
        }
        if (c == u'<' && i + 1 < limit && (p[i + 1].isLetter() || p[i + 1] == u'/')) {
            int e = i + 1;
            if (p[e] == u'/')
                ++e;
            while (e < limit && (p[e].isLetterOrNumber() || p[e] == u'-' || p[e] == u':' || p[e] == u'_' || p[e] == u'.'))
                ++e;
            add(i, e, Tag);
            inTag = true;
            return e;
        }
        if (c == u'&') {
            int e = i + 1;
            while (e < limit && e - i < 12 && (p[e].isLetterOrNumber() || p[e] == u'#'))
                ++e;
            if (e < limit && p[e] == u';' && e > i + 1) {
                add(i, e + 1, Constant);
                return e + 1;
            }
            return i + 1;
        }
        int e = i + 1; // text: up to the next tag, entity or line
        while (e < limit && p[e] != u'<' && p[e] != u'&' && p[e] != u'\n')
            ++e;
        return e;
    }

    // ---- line modes ----

    void diffLine(int i, int le) {
        const QStringView line(p + i, le - i);
        if (line.startsWith(u"+++") || line.startsWith(u"---") || line.startsWith(u"diff ")
            || line.startsWith(u"index ") || line.startsWith(u"new file") || line.startsWith(u"deleted file")
            || line.startsWith(u"similarity ") || line.startsWith(u"rename ") || line.startsWith(u"old mode")
            || line.startsWith(u"new mode"))
            add(i, le, Meta);
        else if (line.startsWith(u"@@")) {
            const int close = line.indexOf(u"@@", 2);
            add(i, close < 0 ? le : i + close + 2, Hunk);
        } else if (line.startsWith(u'+'))
            add(i, le, Inserted);
        else if (line.startsWith(u'-'))
            add(i, le, Deleted);
        else if (line.startsWith(u'\\'))
            add(i, le, Comment);
    }

    void markdownLine(int i, int le) {
        const int b = skipBlanks(i, le);
        const QStringView rest(p + b, le - b);
        if (rest.startsWith(u"```") || rest.startsWith(u"~~~")) {
            add(i, le, Meta);
            inFence = !inFence;
            return;
        }
        if (inFence)
            return;
        if (b - i < 4 && rest.startsWith(u'#')) {
            int h = 0;
            while (h < rest.size() && rest[h] == u'#')
                ++h;
            if (h <= 6 && (h == rest.size() || rest[h] == u' ')) {
                add(i, le, Heading);
                return;
            }
        }
        if (rest.startsWith(u'>')) {
            add(i, le, Comment);
            return;
        }
        if ((rest.startsWith(u"---") || rest.startsWith(u"***") || rest.startsWith(u"___")) && rest.trimmed().size() == rest.size()
            && QStringView(rest).toString().count(rest[0]) == rest.size()) {
            add(i, le, Meta);
            return;
        }
        int k = b;
        if (k + 1 < le && QStringLiteral("-*+").contains(p[k]) && p[k + 1] == u' ') {
            add(k, k + 1, Keyword);
            k += 2;
        } else {
            int d = k;
            while (d < le && p[d].isDigit())
                ++d;
            if (d > k && d + 1 < le && (p[d] == u'.' || p[d] == u')') && p[d + 1] == u' ') {
                add(k, d + 1, Keyword);
                k = d + 2;
            }
        }
        while (k < le) { // inline: `code`, [text](url), <!-- comments -->
            const QChar c = p[k];
            if (c == u'`') {
                int run = k;
                while (run < le && p[run] == u'`')
                    ++run;
                const QString ticks(run - k, u'`');
                const int close = QStringView(p, le).indexOf(ticks, run);
                if (close < 0) {
                    k = run;
                    continue;
                }
                add(k, close + ticks.size(), String);
                k = close + ticks.size();
            } else if (c == u']' && k + 1 < le && p[k + 1] == u'(') {
                int e = k + 2;
                while (e < le && p[e] != u')')
                    ++e;
                add(k + 1, qMin(e + 1, le), Property);
                k = e + 1;
            } else if (c == u'<' && at(k, "<!--")) {
                const int close = QStringView(p, le).indexOf(u"-->", k + 4);
                const int e = close < 0 ? le : close + 3;
                add(k, e, Comment);
                k = e;
            } else if ((c == u'*' || c == u'_') && k + 1 < le && p[k + 1] == c) { // **strong**
                const int close = QStringView(p, le).indexOf(QString(2, c), k + 2);
                if (close < 0) {
                    k += 2;
                    continue;
                }
                add(k, close + 2, Type);
                k = close + 2;
            } else {
                ++k;
            }
        }
    }

    // A value after `key:` / `key =`: quoted strings, numbers, constants, variables and
    // trailing comments; bare words stay plain.
    int valueTokens(int k, int le, bool yaml, bool toml) {
        static const QSet<QString> constants = words("true false null yes no on off ~ nan inf none");
        while (k < le) {
            const QChar c = p[k];
            if (isBlank(c) || c == u',' || c == u'[' || c == u']' || c == u'{' || c == u'}' || c == u'=') {
                ++k;
                continue;
            }
            if (c == u'#' && (k == 0 || isBlank(p[k - 1]))) {
                add(k, le, Comment);
                return le;
            }
            if (c == u';' && !yaml && !toml && isBlank(p[k - 1])) {
                add(k, le, Comment);
                return le;
            }
            if (toml && (at(k, "\"\"\"") || at(k, "'''"))) {
                const int e = tripleEnd(k, c);
                add(k, e, String);
                return e;
            }
            if (c == u'"' || c == u'\'') {
                const int e = stringEnd(k, c, false, c == u'"');
                add(k, e, String);
                k = e;
                continue;
            }
            if (!yaml && c == u'$') {
                int e = k + 1;
                if (e < le && p[e] == u'{') {
                    while (e < le && p[e] != u'}')
                        ++e;
                    ++e;
                } else {
                    while (e < le && isIdentChar(p[e], false))
                        ++e;
                }
                add(k, e, Variable);
                k = e;
                continue;
            }
            if (yaml && (c == u'&' || c == u'*') && k + 1 < le && isIdentChar(p[k + 1], false)) {
                int e = k + 1;
                while (e < le && !isBlank(p[e]))
                    ++e;
                add(k, e, Variable);
                k = e;
                continue;
            }
            if (yaml && c == u'!') {
                int e = k + 1;
                while (e < le && !isBlank(p[e]))
                    ++e;
                add(k, e, Type);
                k = e;
                continue;
            }
            if (yaml && (c == u'|' || c == u'>')) {
                int e = k + 1;
                while (e < le && (p[e] == u'-' || p[e] == u'+' || p[e].isDigit()))
                    ++e;
                if (skipBlanks(e, le) == le || p[skipBlanks(e, le)] == u'#') {
                    add(k, e, Meta);
                    blockScalarIndent = -2; // the caller records the key's indent
                    k = e;
                    continue;
                }
            }
            int e = k; // a bare word
            while (e < le && !isBlank(p[e]) && p[e] != u',' && p[e] != u']' && p[e] != u'}' && p[e] != u'#')
                ++e;
            if (e == k)
                e = k + 1;
            const QStringView w(p + k, e - k);
            bool numeric = (w.front().isDigit() || ((w.front() == u'-' || w.front() == u'+') && w.size() > 1 && w[1].isDigit()));
            for (QChar ch : w)
                numeric &= ch.isDigit() || QStringLiteral("._-+:eExXabcdefABCDEFTZ").contains(ch);
            if (constants.contains(w.toString().toLower()))
                add(k, e, Constant);
            else if (numeric)
                add(k, e, Number);
            k = e;
        }
        return k;
    }

    void yamlLine(int i, int le) {
        const int b = skipBlanks(i, le);
        const int indent = b - i;
        if (blockScalarIndent >= 0) { // the lines of a | or > block
            if (b == le || indent > blockScalarIndent) {
                add(b, le, String);
                return;
            }
            blockScalarIndent = -1;
        }
        if (b == le)
            return;
        const QStringView rest(p + b, le - b);
        if (rest.startsWith(u'#')) {
            add(b, le, Comment);
            return;
        }
        if (indent == 0 && (rest == u"---" || rest == u"..." || rest.startsWith(u"--- ") || rest.startsWith(u"%"))) {
            add(i, le, Meta);
            return;
        }
        int k = b;
        int keyIndent = indent;
        while (k + 1 <= le && p[k] == u'-' && (k + 1 == le || p[k + 1] == u' ')) { // list items
            add(k, k + 1, Keyword);
            k = skipBlanks(k + 1, le);
            keyIndent = k - i;
        }
        // key: (bare or quoted)
        int colon = -1;
        if (k < le && (p[k] == u'"' || p[k] == u'\'')) {
            const int e = stringEnd(k, p[k], false);
            const int a = skipBlanks(e, le);
            if (a < le && p[a] == u':')
                colon = a, add(k, e, Property);
        } else {
            for (int j = k; j < le; ++j) {
                if (p[j] == u'#' && j > k && isBlank(p[j - 1]))
                    break;
                if (p[j] == u':' && (j + 1 == le || isBlank(p[j + 1]))) {
                    colon = j;
                    break;
                }
                if (p[j] == u'"' || p[j] == u'\'' || p[j] == u'{' || p[j] == u'[')
                    break;
            }
            if (colon > k)
                add(k, colon, Property);
        }
        if (colon >= 0)
            k = colon + 1;
        blockScalarIndent = -1;
        valueTokens(k, le, true, false);
        if (blockScalarIndent == -2)
            blockScalarIndent = keyIndent;
    }

    // TOML and ini/env: [sections], key = value, comments.
    int keyValueLine(int i, int le, bool toml) {
        // where to carry on: the next line, or past the line a multi-line string ended on
        // (the rest of that line stays plain)
        auto after = [this, le](int e) { return e > le ? lineEnd(e) + 1 : le + 1; };
        const int b = skipBlanks(i, le);
        if (b == le)
            return le + 1;
        const QChar c = p[b];
        if (c == u'#' || (!toml && c == u';')) {
            add(b, le, Comment);
            return le + 1;
        }
        if (c == u'[') {
            int e = b;
            while (e < le && p[e] != u']')
                ++e;
            while (e < le && p[e] == u']')
                ++e;
            add(b, e, Type);
            return after(valueTokens(e, le, false, toml));
        }
        int k = b;
        if (!toml && at(k, "export ")) {
            add(k, k + 6, Keyword);
            k = skipBlanks(k + 7, le);
        }
        int sep = k;
        while (sep < le && p[sep] != u'=' && !(!toml && p[sep] == u':'))
            ++sep;
        if (sep == le) // no key: a bare value line (an array continuing, say)
            return after(valueTokens(k, le, false, toml));
        int keyEnd = sep;
        while (keyEnd > k && isBlank(p[keyEnd - 1]))
            --keyEnd;
        add(k, keyEnd, Property);
        return after(valueTokens(sep + 1, le, false, toml));
    }
};

const Lang &lookup(const QString &id) {
    const auto &all = languages();
    auto it = all.constFind(id.isEmpty() ? QStringLiteral("text") : id);
    return it != all.constEnd() && id != u"*" ? *it : *all.constFind(QStringLiteral("*"));
}

double luminance(const QColor &c) {
    auto lin = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
    return .2126 * lin(c.redF()) + .7152 * lin(c.greenF()) + .0722 * lin(c.blueF());
}
double contrast(const QColor &a, const QColor &b) {
    double la = luminance(a), lb = luminance(b);
    if (la < lb)
        std::swap(la, lb);
    return (la + .05) / (lb + .05);
}
QColor mix(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}
// The colour, nudged toward the foreground until it reads on the background.
QColor readable(const QColor &color, const QColor &background, const QColor &foreground, double minimum) {
    QColor c = color.isValid() ? color : foreground;
    for (int step = 1; step <= 10 && contrast(c, background) < minimum; ++step)
        c = mix(color, foreground, step / 10.0);
    return c;
}

void escapeInto(QString &out, QStringView text) {
    for (QChar c : text) {
        switch (c.unicode()) {
        case '<': out += QLatin1String("&lt;"); break;
        case '>': out += QLatin1String("&gt;"); break;
        case '&': out += QLatin1String("&amp;"); break;
        case '"': out += QLatin1String("&quot;"); break;
        case '\r': break;
        case '\t': out += c; break;
        // characters the rich text engine would take as structure: line and paragraph
        // separators, frame markers (U+FDD0, U+FDD1), object replacement, controls
        case 0x2028: case 0x2029: case 0xFDD0: case 0xFDD1: case 0xFFFC: out += QChar(0xFFFD); break;
        default: out += (c.unicode() < 0x20 || c.unicode() == 0x7F) ? QChar(0xFFFD) : c;
        }
    }
}

} // namespace

const char *kindName(Kind kind) {
    static const char *const names[KindCount] = {"plain",   "keyword", "type",     "function", "string", "number",
                                                 "constant", "comment", "variable", "property", "attribute", "tag",
                                                 "meta",    "heading", "inserted", "deleted",  "hunk",   "prompt"};
    return kind < KindCount ? names[kind] : "?";
}

QString languageId(const QString &info) {
    QString word = info.trimmed().section(u' ', 0, 0).toLower();
    // {.python}, python{title=…}, js:app.js, python,linenos
    while (word.startsWith(u'{') || word.startsWith(u'.'))
        word.remove(0, 1);
    for (QChar stop : {u'}', u'{', u':', u',', u';'}) {
        const int k = word.indexOf(stop);
        if (k >= 0)
            word.truncate(k);
    }
    const auto it = aliases().constFind(word);
    if (it != aliases().constEnd())
        return *it;
    QString clean;
    for (QChar c : word)
        if (c.isLetterOrNumber() || QStringLiteral("+#-_.").contains(c))
            clean += c;
    return clean.left(20);
}

QString label(const QString &id) {
    if (id.isEmpty() || id == u"*")
        return QStringLiteral("text");
    if (id == u"cpp")
        return QStringLiteral("c++");
    return id;
}

bool isKnown(const QString &id) { return !id.isEmpty() && id != u"*" && languages().contains(id); }

QList<Token> tokenize(const QString &code, const QString &language) {
    return Scanner(code, lookup(languageId(language))).run();
}

Palette Palette::make(const QColor &bg, const QColor &fg, const QColor &muted, const QColor &red, const QColor &green,
                      const QColor &yellow, const QColor &orange, const QColor &blue, const QColor &magenta,
                      const QColor &cyan) {
    Palette p;
    auto set = [&](Kind k, const QColor &c, double minimum = 4.0) { p.color[k] = readable(c, bg, fg, minimum); };
    set(Plain, fg, 1);
    set(Keyword, magenta);
    set(Type, cyan);
    set(Function, blue);
    set(String, green);
    set(Number, orange);
    set(Constant, orange);
    set(Comment, muted, 3.2);
    set(Variable, red);
    set(Property, blue);
    set(Attribute, yellow);
    set(Tag, red);
    set(Meta, yellow);
    set(Heading, blue);
    set(Inserted, green);
    set(Deleted, red);
    set(Hunk, cyan);
    set(Prompt, muted, 3.2);
    const bool light = luminance(bg) > .4;
    p.insertedBackground = mix(bg, green, light ? .16 : .13);
    p.deletedBackground = mix(bg, red, light ? .14 : .12);
    return p;
}

namespace {

// Walks the code line by line for toHtml() and toDocument(): sink.line(background, empty)
// opens a line (an invalid colour: no background), sink.text(text, kind) adds a run of it,
// sink.more(count) notes the characters a very long line leaves out, sink.endLine() ends it.
template <typename Sink>
void walk(const QString &code, const QList<Token> &tokens, const Palette &palette, int lines, Sink &sink) {
    // which lines to render
    QList<int> starts{0};
    for (int i = 0; i < code.size(); ++i)
        if (code[i] == u'\n')
            starts.append(i + 1);
    int first = 0, last = starts.size();
    if (lines > 0)
        last = qMin(last, lines);
    else if (lines < 0)
        first = qMax(0, last + lines);
    // room for what is rendered (a folded block renders 20 lines, not the whole code)
    sink.reserve(qMin<qsizetype>((last < starts.size() ? starts[last] : code.size()) - starts[first], qsizetype(last - first) * MaxLine),
                 last - first);
    int t = 0;
    for (int ln = first; ln < last; ++ln) {
        const int ls = starts[ln];
        const int full = ln + 1 < starts.size() ? starts[ln + 1] - 1 : code.size();
        // a minified line would stall layout: show its start (copying stays exact)
        const int le = qMin(full, ls + MaxLine);
        while (t < tokens.size() && tokens[t].start + tokens[t].length <= ls)
            ++t;
        QColor background;
        if (t < tokens.size() && tokens[t].start <= ls && (tokens[t].kind == Inserted || tokens[t].kind == Deleted))
            background = tokens[t].kind == Inserted ? palette.insertedBackground : palette.deletedBackground;
        const bool empty = le == ls || (le == ls + 1 && code[ls] == u'\r');
        sink.line(background, empty);
        if (empty)
            continue;
        int pos = ls;
        int k = t;
        while (k < tokens.size() && tokens[k].start < le) {
            const Token &tok = tokens[k];
            const int a = qMax(tok.start, pos), b = qMin(tok.start + tok.length, le);
            if (a > pos)
                sink.text(QStringView(code).mid(pos, a - pos), Plain);
            if (b > a) {
                sink.text(QStringView(code).mid(a, b - a), tok.kind);
                pos = b;
            }
            if (tok.start + tok.length > le)
                break; // continues on the next line
            ++k;
        }
        if (pos < le)
            sink.text(QStringView(code).mid(pos, le - pos), Plain);
        if (full > le)
            sink.more(full - le);
        sink.endLine();
    }
}

// Text as the document takes it: the characters it would take as structure (line and
// paragraph separators, frame markers, object replacement, controls) become U+FFFD; \r goes.
QString clean(QStringView text) {
    QString out;
    out.reserve(text.size());
    for (QChar c : text) {
        switch (c.unicode()) {
        case '\r': break;
        case '\t': out += c; break;
        case 0x2028: case 0x2029: case 0xFDD0: case 0xFDD1: case 0xFFFC: out += QChar(0xFFFD); break;
        default: out += (c.unicode() < 0x20 || c.unicode() == 0x7F) ? QChar(0xFFFD) : c;
        }
    }
    return out;
}

} // namespace

QString toHtml(const QString &code, const QString &language, const Palette &palette, int lines) {
    const QString id = languageId(language);
    struct Sink {
        QString style[KindCount];
        const QString lineStyle = QStringLiteral("margin:0;white-space:pre-wrap;line-height:128%");
        QString out;
        bool empty = false;
        void reserve(qsizetype chars, int count) { out.reserve(chars * 3 / 2 + count * 90 + 64); }
        void line(const QColor &background, bool isEmpty) {
            empty = isEmpty;
            const QString bg = background.isValid() ? QStringLiteral(";background-color:") + background.name() : QString();
            if (empty)
                out += QStringLiteral("<p style=\"-qt-paragraph-type:empty;") + lineStyle + bg + QStringLiteral("\"><br /></p>");
            else
                out += QStringLiteral("<p style=\"") + lineStyle + bg + QStringLiteral("\">");
        }
        void text(QStringView t, Kind kind) {
            if (kind != Plain) {
                out += style[kind];
                escapeInto(out, t);
                out += QLatin1String("</span>");
            } else {
                escapeInto(out, t);
            }
        }
        void more(int count) {
            out += style[Comment] + QStringLiteral("  … %1 more characters").arg(QLocale().toString(count)) + QLatin1String("</span>");
        }
        void endLine() {
            if (!empty)
                out += QLatin1String("</p>");
        }
    } sink;
    for (int k = 1; k < KindCount; ++k) {
        sink.style[k] = QStringLiteral("<span style=\"color:%1%2\">")
                            .arg(palette.color[k].name(),
                                 k == Comment ? QStringLiteral(";font-style:italic")
                                 : k == Heading || (k == Meta && id == u"diff") ? QStringLiteral(";font-weight:600")
                                                                                      : QString());
    }
    walk(code, Scanner(code, lookup(id)).run(), palette, lines, sink);
    sink.out.squeeze(); // it is cached: keep only what it holds
    return sink.out;
}

void toDocument(QTextDocument &doc, const QString &code, const QString &language, const Palette &palette, int lines) {
    const QString id = languageId(language);
    struct Sink {
        QTextCursor cur;
        QTextCharFormat format[KindCount];
        bool first = true;
        void reserve(qsizetype, int) {}
        void line(const QColor &background, bool) {
            QTextBlockFormat bf; // (no margins)
            QTextCharFormat cf;
            bf.setLineHeight(128, QTextBlockFormat::ProportionalHeight);
            if (background.isValid()) {
                // the line's colour, also in its block's character format (the HTML import puts
                // it there, and that is what a TextEdit paints across the line)
                bf.setBackground(QColor(background.rgb())); // (8 bits a channel, as toHtml's)
                cf.setBackground(bf.background());
            }
            if (first) {
                cur.setBlockFormat(bf);
                cur.setBlockCharFormat(cf);
            } else {
                cur.insertBlock(bf, cf);
            }
            first = false;
        }
        void text(QStringView t, Kind kind) { cur.insertText(clean(t), format[kind]); }
        void more(int count) { cur.insertText(QStringLiteral("  … %1 more characters").arg(QLocale().toString(count)), format[Comment]); }
        void endLine() {}
    } sink{QTextCursor(&doc)};
    for (int k = 1; k < KindCount; ++k) {
        QTextCharFormat &f = sink.format[k];
        f.setForeground(QColor(palette.color[k].rgb()));
        if (k == Comment)
            f.setFontItalic(true);
        else if (k == Heading || (k == Meta && id == u"diff"))
            f.setFontWeight(600);
    }
    sink.cur.beginEditBlock();
    walk(code, Scanner(code, lookup(id)).run(), palette, lines, sink);
    sink.cur.endEditBlock();
}

} // namespace Highlight
