#include "markdown.h"

#include <QColor>
#include <QCryptographicHash>
#include <QFont>
#include <QFontDatabase>
#include <QList>
#include <QRegularExpression>
#include <QUrl>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include "theme.h"

Markdown::Markdown(Theme *theme, QObject *parent) : QObject(parent), m_theme(theme) {
    themeChanged();
    connect(theme, &Theme::changed, this, &Markdown::themeChanged);
}

void Markdown::themeChanged() {
    const Theme &t = *m_theme;
    m_palette = Highlight::Palette::make(QColor(t.sunken()), QColor(t.foreground()), QColor(t.muted()), QColor(t.red()),
                                         QColor(t.green()), QColor(t.yellow()), QColor(t.orange()), QColor(t.blue()),
                                         QColor(t.magenta()), QColor(t.cyan()));
    m_prose.clear();
    m_code.clear();
    m_cacheChars = 0;
    ++m_revision;
    emit changed();
}

void Markdown::setChatTitles(const QHash<QString, QString> &titles) {
    if (titles == m_chatTitles)
        return;
    m_chatTitles = titles;
    m_prose.clear(); // (rendered with the old titles; code blocks don't link chats)
    m_cacheChars = 0;
    for (const QString &v : std::as_const(m_code))
        m_cacheChars += v.capacity();
    ++m_revision;
    emit changed();
}

namespace {

struct Fence {
    int indent = 0;
    int base = 0; // the content column of the list item it sits in (0 outside lists)
    QChar ch;
    int length = 0;
    QString info;
};

int leadingSpaces(QStringView line) {
    int i = 0;
    while (i < line.size() && line[i] == u' ')
        ++i;
    return i;
}

// ``` or ~~~ (three or more), indented at most three spaces past `base` (the content column
// of the list item it is in); a backtick fence's info string has no backticks (```inline```
// is not a fence).
bool openingFence(QStringView line, Fence *f, int base) {
    const int i = leadingSpaces(line);
    if (i < base || i - base > 3 || i >= line.size() || (line[i] != u'`' && line[i] != u'~'))
        return false;
    int j = i;
    while (j < line.size() && line[j] == line[i])
        ++j;
    if (j - i < 3)
        return false;
    const QStringView info = line.mid(j).trimmed();
    if (line[i] == u'`' && info.contains(u'`'))
        return false;
    *f = {i, base, line[i], j - i, info.toString()};
    return true;
}

// The same character, at least as many, nothing after but spaces.
bool closingFence(QStringView line, const Fence &f) {
    const int i = leadingSpaces(line);
    if (i > f.base + 3)
        return false;
    int j = i;
    while (j < line.size() && line[j] == f.ch)
        ++j;
    return j - i >= f.length && line.mid(j).trimmed().isEmpty();
}

// While streaming: a last, unfinished line that may yet close the fence ("`", "``").
bool mayCloseFence(QStringView line, const Fence &f) {
    const int i = leadingSpaces(line);
    if (i > f.base + 3 || line.isEmpty())
        return false;
    for (int j = i; j < line.size(); ++j)
        if (line[j] != f.ch)
            return false;
    return true;
}

// While streaming: a last, unfinished prose line that may yet open a fence ("`", "``",
// or "```py" whose language is still arriving).
bool mayOpenFence(QStringView line, int base) {
    const int i = leadingSpaces(line);
    if (i < base || i - base > 3 || i >= line.size() || (line[i] != u'`' && line[i] != u'~'))
        return false;
    int j = i;
    while (j < line.size() && line[j] == line[i])
        ++j;
    if (j - i < 3)
        return j == line.size();
    return !(line[i] == u'`' && line.mid(j).contains(u'`'));
}

int indentColumns(QStringView line) {
    int cols = 0;
    for (QChar c : line) {
        if (c == u' ')
            ++cols;
        else if (c == u'\t')
            cols += 4 - cols % 4;
        else
            break;
    }
    return cols;
}

// Removes up to `columns` of leading indentation.
QString dedent(QStringView line, int columns) {
    int cols = 0, i = 0;
    while (i < line.size() && cols < columns && (line[i] == u' ' || line[i] == u'\t')) {
        cols += line[i] == u'\t' ? 4 - cols % 4 : 1;
        ++i;
    }
    return line.mid(i).toString();
}

bool isBlankLine(QStringView line) { return line.trimmed().isEmpty(); }

// A list item's content column ("  - x" → 4, "1.  x" → 4), or -1 when the line isn't one.
int listItemContent(QStringView line) {
    const int i = leadingSpaces(line);
    if (i >= line.size())
        return -1;
    int m = i; // the marker's end
    if (line[i] == u'-' || line[i] == u'*' || line[i] == u'+') {
        m = i + 1;
    } else {
        while (m < line.size() && m - i < 9 && line[m].isDigit())
            ++m;
        if (m == i || m >= line.size() || (line[m] != u'.' && line[m] != u')'))
            return -1;
        ++m;
    }
    if (m < line.size() && line[m] != u' ' && line[m] != u'\t')
        return -1;
    int c = m;
    while (c < line.size() && line[c] == u' ' && c - m < 5)
        ++c;
    return (c == line.size() || c - m > 4) ? m + 1 : c; // an empty item, or indented code after it
}

} // namespace

QList<Markdown::Segment> Markdown::split(const QString &source, bool streaming) {
    QString text = source;
    text.replace(QLatin1String("\r\n"), QLatin1String("\n"));
    QList<QStringView> lines = QStringView(text).split(u'\n');
    // a final "\n" ends the last line; without one, the last line may still be arriving
    const bool lastUnfinished = !text.endsWith(u'\n');
    if (!lastUnfinished)
        lines.removeLast();
    auto unfinished = [&](int i) { return streaming && lastUnfinished && i == lines.size() - 1; };

    QList<Segment> out;
    QStringList prose;
    auto flush = [&] {
        const QString md = prose.join(u'\n');
        if (!md.trimmed().isEmpty())
            out.append({Segment::Prose, md, {}, true});
        prose.clear();
    };
    bool inList = false, previousBlank = true;
    QList<int> items; // content columns of the open list items, outermost first
    auto baseFor = [&](QStringView line) { // the content column of the item a line sits in
        const int n = leadingSpaces(line);
        for (int k = items.size() - 1; k >= 0; --k)
            if (items[k] <= n)
                return items[k];
        return 0;
    };
    for (int i = 0; i < lines.size(); ++i) {
        const QStringView line = lines[i];
        const int base = inList ? baseFor(line) : 0;
        Fence f;
        if (openingFence(line, &f, base)) {
            if (unfinished(i))
                break; // its language may still be arriving
            flush();
            Segment code{Segment::Code, {}, Highlight::languageId(f.info), false};
            QStringList body;
            int k = i + 1;
            for (; k < lines.size(); ++k) {
                if (unfinished(k) && mayCloseFence(lines[k], f))
                    break; // held back: it may be the closing fence
                if (closingFence(lines[k], f)) {
                    code.closed = true;
                    break;
                }
                body.append(dedent(lines[k], f.indent));
            }
            code.text = body.join(u'\n');
            out.append(code);
            i = k;
            previousBlank = true;
            continue;
        }
        if (unfinished(i) && mayOpenFence(line, base))
            break;
        // indented code (four columns), outside lists, after a blank line
        if (!inList && previousBlank && !isBlankLine(line) && indentColumns(line) >= 4) {
            int k = i;
            while (k < lines.size() && (isBlankLine(lines[k]) || indentColumns(lines[k]) >= 4))
                ++k;
            while (k > i && isBlankLine(lines[k - 1])) // trailing blank lines go back to prose
                --k;
            QStringList body;
            for (int j = i; j < k; ++j)
                body.append(dedent(lines[j], 4));
            flush();
            out.append({Segment::Code, body.join(u'\n'), {}, true});
            i = k - 1;
            previousBlank = false;
            continue;
        }
        const bool blank = isBlankLine(line);
        if (const int content = listItemContent(line); content >= 0) {
            const int marker = leadingSpaces(line);
            while (!items.isEmpty() && items.last() > marker) // its siblings and their children end
                items.removeLast();
            items.append(content);
            inList = true;
        } else if (!blank && indentColumns(line) == 0) {
            inList = false;
            items.clear();
        }
        previousBlank = blank;
        prose.append(line.toString());
    }
    flush();
    return out;
}

QVariantList Markdown::segments(const QString &markdown, int px, bool streaming) const {
    QVariantList out;
    const QList<Segment> parts = split(markdown, streaming);
    for (int k = 0; k < parts.size(); ++k) {
        const Segment &s = parts[k];
        if (s.kind == Segment::Prose) {
            // while streaming, the last segment is still being written: not worth keeping
            const bool open = streaming && k == parts.size() - 1;
            const QString html = cached(m_prose, {QString::number(px), s.text}, [&] { return render(s.text, px); }, !open);
            out.append(QVariantMap{{"kind", "md"}, {"html", html}, {"lang", QString()}, {"label", QString()},
                                   {"code", QString()}, {"closed", true}, {"lines", 0}});
        } else {
            out.append(QVariantMap{{"kind", "code"}, {"html", QString()}, {"lang", s.lang}, {"label", Highlight::label(s.lang)},
                                   {"code", s.text}, {"closed", s.closed}, {"lines", int(s.text.count(u'\n') + 1)}});
        }
    }
    return out;
}

QString Markdown::renderCached(const QString &markdown, int px) const {
    return cached(m_prose, {QString::number(px), markdown}, [&] { return render(markdown, px); }, true);
}

QString Markdown::highlight(const QString &code, const QString &lang, int lines, bool keep) const {
    return cached(m_code, {lang, QString::number(lines), code},
                  [&] { return Highlight::toHtml(code, lang, m_palette, lines); }, keep);
}

// Finished segments are kept, so each is rendered once. They are found by a digest of what
// they were made from (a block's code isn't held twice), and the caches are bounded by the
// memory they hold, starting over when full.
QString Markdown::cached(QHash<QByteArray, QString> &cache, std::initializer_list<QStringView> parts,
                         const std::function<QString()> &make, bool keep) const {
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (QStringView part : parts) {
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(part.data()), part.size() * qsizetype(sizeof(QChar))));
        hash.addData(QByteArrayView("\x1f\0", 2));
    }
    const QByteArray key = hash.result();
    auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return *it;
    const QString value = make();
    if (!keep)
        return value;
    const qsizetype size = key.size() / 2 + value.capacity(); // in QChars
    m_cacheChars += size;
    if (m_cacheChars > 8'000'000) {
        m_prose.clear();
        m_code.clear();
        m_cacheChars = size;
    }
    cache.insert(key, value);
    return value;
}

static bool isCodeBlock(const QTextBlock &b) {
    const QTextBlockFormat f = b.blockFormat();
    return f.hasProperty(QTextFormat::BlockCodeFence) || f.hasProperty(QTextFormat::BlockCodeLanguage);
}

QString Markdown::render(const QString &markdown, int px) const {
    // Agent-written markdown is untrusted: raw HTML is not interpreted, and images (in any
    // markdown form) become links below, so rendering never loads anything.
    QTextDocument doc;
    QFont base;
    base.setPixelSize(px);
    doc.setDefaultFont(base);
    doc.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML));
    QList<QPair<int, QString>> images; // position, source

    const QColor text(m_theme->foreground()), strong(m_theme->strong()), accent(m_theme->accent()),
        link(m_theme->cyan()), sunken(m_theme->sunken());
    QColor chip = accent;
    chip.setAlphaF(0.13);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPixelSize(px - 1);
    mono.setFixedPitch(true); // (the system's fixed font doesn't set the flag; without it
                              // setFont() clears FontFixedPitch and code stops being code)

    QTextCursor cur(&doc);
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        QTextBlockFormat bf = b.blockFormat();
        const int heading = bf.headingLevel();
        const bool code = isCodeBlock(b);
        const bool inList = b.textList() != nullptr;
        if (code) {
            // One shaded panel: no gaps between lines, padding at its top and bottom.
            const bool first = !b.previous().isValid() || !isCodeBlock(b.previous());
            const bool last = !b.next().isValid() || !isCodeBlock(b.next());
            bf.setBackground(sunken);
            bf.setLineHeight(135, QTextBlockFormat::ProportionalHeight);
            bf.setTopMargin(first ? 6 : 0);
            bf.setBottomMargin(last ? 12 : 0);
            bf.setLeftMargin(0);
        } else if (heading > 0) {
            bf.setTopMargin(b.previous().isValid() ? 14 : 0);
            bf.setBottomMargin(6);
            bf.setLineHeight(125, QTextBlockFormat::ProportionalHeight);
        } else {
            bf.setLineHeight(155, QTextBlockFormat::ProportionalHeight);
            bf.setBottomMargin(inList ? 3 : 10);
            bf.setTopMargin(0);
        }
        cur.setPosition(b.position());
        cur.setBlockFormat(bf);

        // Character styling, fragment by fragment.
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid())
                continue;
            QTextCharFormat cf = frag.charFormat();
            if (cf.isImageFormat()) { // identical images side by side share one fragment
                for (int k = 0; k < frag.length(); ++k)
                    images.append({frag.position() + k, cf.toImageFormat().name()});
                continue;
            }
            if (code) {
                cf.setFont(mono);
                cf.setForeground(strong);
            } else if (heading > 0) {
                // The importer sizes headings relatively; replace that with a pixel size.
                cf.clearProperty(QTextFormat::FontPointSize);
                cf.clearProperty(QTextFormat::FontSizeAdjustment);
                cf.setProperty(QTextFormat::FontPixelSize, heading == 1 ? px + 7 : heading == 2 ? px + 4 : px + 2);
                cf.setFontWeight(QFont::DemiBold);
                cf.setForeground(strong);
            } else if (cf.fontFixedPitch() || cf.font().fixedPitch()) {
                cf.setFont(mono);
                cf.setForeground(strong);
                cf.setBackground(chip);
            } else if (cf.isAnchor()) {
                cf.setForeground(link);
                cf.setFontUnderline(false);
            } else if (cf.fontWeight() >= QFont::DemiBold) {
                cf.setForeground(strong);
            } else {
                cf.setForeground(text);
            }
            cur.setPosition(frag.position());
            cur.setPosition(frag.position() + frag.length(), QTextCursor::KeepAnchor);
            cur.setCharFormat(cf);
        }
    }
    // Images become links to their source (back to front, so positions stay valid).
    for (auto it = images.crbegin(); it != images.crend(); ++it) {
        QTextCharFormat lf;
        lf.setAnchor(true);
        lf.setAnchorHref(it->second);
        lf.setForeground(link);
        const QString name = QUrl(it->second).fileName();
        cur.setPosition(it->first);
        cur.setPosition(it->first + 1, QTextCursor::KeepAnchor);
        cur.insertText(QStringLiteral("▣ ") + (name.isEmpty() ? QObject::tr("image") : name), lf);
    }
    linkChats(doc, px);
    return doc.toHtml();
}

// A chat's id as agents write it: t + 10 hex digits, not within a longer word, a path, a
// branch (sb/t…), a flag (--thread=t…) or a file name (t….json).
static const QRegularExpression &chatIdPattern() {
    static const QRegularExpression id(QStringLiteral("(?<![\\w/.=-])t[0-9a-f]{10}(?![\\w/=-]|\\.\\w)"));
    return id;
}

// `plain` with each known chat's id replaced: escaped text and links (StyledText), or titles.
static QString swapChatIds(const QString &plain, const QHash<QString, QString> &titles, bool links) {
    QString out;
    qsizetype at = 0;
    const auto text = [&](QStringView s) {
        if (!links)
            out += s;
        else
            // (StyledText collapses runs of spaces: all but the last of a run kept as &nbsp;)
            out += s.toString().toHtmlEscaped().replace(QLatin1Char('\n'), QLatin1String("<br>")).replace(QRegularExpression(QStringLiteral(" (?= )")), QStringLiteral("&nbsp;"));
    };
    if (!titles.isEmpty())
        for (auto it = chatIdPattern().globalMatch(plain); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            const QString title = titles.value(m.captured()).simplified();
            if (title.isEmpty())
                continue;
            text(QStringView(plain).mid(at, m.capturedStart() - at));
            if (links)
                out += QStringLiteral("<a href=\"chat:%1\">%2</a>").arg(m.captured(), title.toHtmlEscaped()); // (coloured by the Text's linkColor)
            else
                out += title;
            at = m.capturedEnd();
        }
    text(QStringView(plain).mid(at));
    return out;
}

QString Markdown::chatLinked(const QString &plain) const {
    return swapChatIds(plain, m_chatTitles, true);
}

QString Markdown::chatTitled(const QString &plain) const {
    return swapChatIds(plain, m_chatTitles, false);
}

// A known chat's id in prose becomes a link to it, showing its title in the accent colour.
// In inline code only when the code is the id alone (`t1b35c7a398`, as agents often write it;
// not a command line or a file name around it). Not in code blocks, in links, or within a
// longer word, path, branch or file name (sb/t352ba40e61, t352ba40e61.json stay as written).
void Markdown::linkChats(QTextDocument &doc, int px) const {
    if (m_chatTitles.isEmpty())
        return;
    const QRegularExpression &id = chatIdPattern();
    QList<QPair<QTextCursor, QString>> hits;
    for (QTextCursor c = doc.find(id, 0, QTextDocument::FindCaseSensitively); !c.isNull(); c = doc.find(id, c, QTextDocument::FindCaseSensitively)) {
        const QString title = m_chatTitles.value(c.selectedText());
        if (title.isEmpty() || isCodeBlock(c.block()))
            continue;
        QTextCursor inside(c.document());
        inside.setPosition(c.selectionStart() + 1); // (the format of the id's first character)
        const QTextCharFormat f = inside.charFormat();
        if (f.isAnchor())
            continue;
        if (f.fontFixedPitch() || f.font().fixedPitch()) { // inline code: only the id alone
            bool alone = false;
            for (auto it = c.block().begin(); !it.atEnd(); ++it)
                if (const QTextFragment fr = it.fragment(); fr.contains(c.selectionStart()))
                    alone = fr.text().trimmed() == c.selectedText();
            if (!alone)
                continue;
        }
        hits.append({c, title});
    }
    if (hits.isEmpty())
        return;
    for (auto &[c, title] : hits) { // (cursors follow the edits before them)
        QTextCursor inside(c.document());
        inside.setPosition(c.selectionStart() + 1);
        QTextCharFormat lf = inside.charFormat(); // (keeps bold, a heading's size)
        if (lf.fontFixedPitch() || lf.font().fixedPitch()) { // out of the code chip: prose
            QFont prose;
            prose.setPixelSize(px);
            lf.setFont(prose);
            lf.clearBackground();
        }
        lf.setFontWeight(qMax(lf.fontWeight(), int(QFont::Medium)));
        lf.setForeground(QColor(m_theme->accent()));
        lf.setFontUnderline(false); // (as the other links: the colour says it's one)
        lf.setAnchor(true);
        lf.setAnchorHref(QStringLiteral("chat:") + c.selectedText());
        c.insertText(title.simplified(), lf);
    }
}
