#include "markdown.h"

#include <QColor>
#include <QFont>
#include <QFontDatabase>
#include <QList>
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

namespace {

struct Fence {
    int indent = 0;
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

// ``` or ~~~ (three or more), indented at most three spaces; a backtick fence's info
// string has no backticks (```inline``` is not a fence).
bool openingFence(QStringView line, Fence *f) {
    const int i = leadingSpaces(line);
    if (i > 3 || i >= line.size() || (line[i] != u'`' && line[i] != u'~'))
        return false;
    int j = i;
    while (j < line.size() && line[j] == line[i])
        ++j;
    if (j - i < 3)
        return false;
    const QStringView info = line.mid(j).trimmed();
    if (line[i] == u'`' && info.contains(u'`'))
        return false;
    *f = {i, line[i], j - i, info.toString()};
    return true;
}

// The same character, at least as many, nothing after but spaces.
bool closingFence(QStringView line, const Fence &f) {
    const int i = leadingSpaces(line);
    if (i > 3)
        return false;
    int j = i;
    while (j < line.size() && line[j] == f.ch)
        ++j;
    return j - i >= f.length && line.mid(j).trimmed().isEmpty();
}

// While streaming: a last, unfinished line that may yet close the fence ("`", "``").
bool mayCloseFence(QStringView line, const Fence &f) {
    const int i = leadingSpaces(line);
    if (i > 3 || line.isEmpty())
        return false;
    for (int j = i; j < line.size(); ++j)
        if (line[j] != f.ch)
            return false;
    return true;
}

// While streaming: a last, unfinished prose line that may yet open a fence ("`", "``",
// or "```py" whose language is still arriving).
bool mayOpenFence(QStringView line) {
    const int i = leadingSpaces(line);
    if (i > 3 || i >= line.size() || (line[i] != u'`' && line[i] != u'~'))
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

bool isListItem(QStringView line) {
    int i = leadingSpaces(line);
    if (i >= line.size())
        return false;
    if (line[i] == u'-' || line[i] == u'*' || line[i] == u'+')
        return i + 1 == line.size() || line[i + 1] == u' ' || line[i + 1] == u'\t';
    int d = i;
    while (d < line.size() && d - i < 9 && line[d].isDigit())
        ++d;
    return d > i && d < line.size() && (line[d] == u'.' || line[d] == u')')
        && (d + 1 == line.size() || line[d + 1] == u' ' || line[d + 1] == u'\t');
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
    for (int i = 0; i < lines.size(); ++i) {
        const QStringView line = lines[i];
        Fence f;
        if (openingFence(line, &f)) {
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
        if (unfinished(i) && mayOpenFence(line))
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
        if (isListItem(line))
            inList = true;
        else if (!blank && indentColumns(line) == 0)
            inList = false;
        previousBlank = blank;
        prose.append(line.toString());
    }
    flush();
    return out;
}

QVariantList Markdown::segments(const QString &markdown, int px, bool streaming) const {
    QVariantList out;
    for (const Segment &s : split(markdown, streaming)) {
        if (s.kind == Segment::Prose) {
            const QString html = cached(m_prose, QString::number(px) + u'\x1f' + s.text, [&] { return render(s.text, px); });
            out.append(QVariantMap{{"kind", "md"}, {"html", html}, {"lang", QString()}, {"code", QString()},
                                   {"closed", true}, {"lines", 0}});
        } else {
            out.append(QVariantMap{{"kind", "code"}, {"html", QString()}, {"lang", s.lang}, {"code", s.text},
                                   {"closed", s.closed}, {"lines", int(s.text.count(u'\n') + 1)}});
        }
    }
    return out;
}

QString Markdown::highlight(const QString &code, const QString &lang, int lines) const {
    return cached(m_code, lang + u'\x1f' + QString::number(lines) + u'\x1f' + code,
                  [&] { return Highlight::toHtml(code, lang, m_palette, lines); });
}

// A streaming answer adds a version of its last segment every few frames, so the caches are
// bounded by size and simply start over when full.
QString Markdown::cached(QHash<QString, QString> &cache, const QString &key, const std::function<QString()> &make) const {
    auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return *it;
    const QString value = make();
    m_cacheChars += key.size() + value.size();
    if (m_cacheChars > 8'000'000) {
        m_prose.clear();
        m_code.clear();
        m_cacheChars = key.size() + value.size();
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
    return doc.toHtml();
}
