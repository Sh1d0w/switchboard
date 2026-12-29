#include "markdown.h"
#include "mentions.h"

#include <QColor>
#include <QCryptographicHash>
#include <QFont>
#include <QFontDatabase>
#include <QList>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <type_traits>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextLayout>
#include <QTextTable>
#include <QAbstractTextDocumentLayout>
#include <algorithm>
#include <cmath>

#include "hexcolors.h"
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
    clearCaches();
    ++m_revision;
    emit changed();
}

void Markdown::setChatTitles(const QHash<QString, QString> &titles) {
    if (titles == m_chatTitles)
        return;
    m_chatTitles = titles;
    m_prose.clear(); // (rendered with the old titles; code blocks don't link chats)
    m_proseDocs.clear();
    m_tableDocs.clear();
    m_cacheChars = 0;
    for (const QString &v : std::as_const(m_code))
        m_cacheChars += v.capacity();
    for (const Content &d : std::as_const(m_codeDocs))
        m_cacheChars += d.size;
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

// A table row's cells, as GitHub reads them: the outer pipes dropped; an escaped pipe, and a
// pipe in inline code, stay in their cell.
QStringList tableCells(QStringView line) {
    QStringView s = line.trimmed();
    if (s.startsWith(u'|'))
        s = s.mid(1);
    if (s.endsWith(u'|') && !s.endsWith(u"\\|"))
        s.chop(1);
    QStringList out;
    QString cur;
    bool code = false;
    for (qsizetype k = 0; k < s.size(); ++k) {
        const QChar c = s[k];
        if (c == u'\\' && k + 1 < s.size() && s[k + 1] == u'|') {
            cur += QLatin1String("\\|");
            ++k;
            continue;
        }
        if (c == u'`')
            code = !code;
        if (c == u'|' && !code) {
            out << cur.trimmed();
            cur.clear();
        } else {
            cur += c;
        }
    }
    out << cur.trimmed();
    return out;
}

// A table's delimiter row ("|:---|---:|"): with a pipe, every cell dashes with an optional
// colon at either end. Its number of cells, or 0.
int delimiterCells(QStringView line) {
    if (!line.contains(u'|') || !line.contains(u'-'))
        return 0;
    static const QRegularExpression cell(QStringLiteral("^:?-+:?$"));
    const QStringList cells = tableCells(line);
    for (const QString &c : cells)
        if (!cell.match(c).hasMatch())
            return 0;
    return int(cells.size());
}

// While streaming: a last, unfinished line that may yet be a delimiter row ("|", "| :--").
bool mayBeDelimiter(QStringView line) {
    const QStringView t = line.trimmed();
    if (t.isEmpty())
        return false;
    for (QChar c : t)
        if (c != u'|' && c != u':' && c != u'-' && c != u' ' && c != u'\t')
            return false;
    return true;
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
        // a table: a header row, then a delimiter row with as many cells; its rows run to a
        // blank line or a line with no pipe. In a list item, it stays at the item's depth.
        if (listItemContent(line) < 0 && line.contains(u'|') && leadingSpaces(line) - base <= 3 && i + 1 < lines.size()) {
            const int cells = delimiterCells(lines[i + 1]);
            if (cells > 0 && tableCells(line).size() == cells) {
                const int indent = leadingSpaces(line);
                int k = i;
                QStringList body;
                for (; k < lines.size(); ++k) {
                    if (k > i + 1 && (isBlankLine(lines[k]) || !lines[k].contains(u'|')))
                        break;
                    body.append(dedent(lines[k], indent));
                }
                int level = 0;
                if (inList)
                    for (int c : std::as_const(items))
                        level += c <= indent ? 1 : 0;
                if (level == 0) { // (not in a list: one before it has ended)
                    inList = false;
                    items.clear();
                }
                flush();
                out.append({Segment::Table, body.join(u'\n'), {}, true, level});
                i = k - 1;
                previousBlank = false;
                continue;
            }
            if (unfinished(i + 1) && mayBeDelimiter(lines[i + 1]))
                break; // its delimiter row is arriving: held back, so it doesn't show as text first
        }
        if (streaming && i == lines.size() - 1 && line.trimmed().startsWith(u'|'))
            break; // the last line so far may be a table's header row (its delimiter row not begun)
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
    Q_UNUSED(px) // (the segments are the same at any size; fill() takes it)
    QVariantList out;
    const QList<Segment> parts = split(markdown, streaming);
    for (int k = 0; k < parts.size(); ++k) {
        const Segment &s = parts[k];
        if (s.kind == Segment::Prose) {
            // while streaming, the last segment is still being written: not worth keeping
            const bool open = streaming && k == parts.size() - 1;
            out.append(QVariantMap{{"kind", "md"}, {"md", s.text}, {"keep", !open}, {"lang", QString()}, {"label", QString()},
                                   {"code", QString()}, {"closed", true}, {"lines", 0}, {"indent", 0}});
        } else if (s.kind == Segment::Table) {
            const bool open = streaming && k == parts.size() - 1;
            out.append(QVariantMap{{"kind", "table"}, {"md", s.text}, {"keep", !open}, {"lang", QString()}, {"label", QString()},
                                   {"code", QString()}, {"closed", true}, {"lines", 0}, {"indent", s.level * listIndent}});
        } else {
            out.append(QVariantMap{{"kind", "code"}, {"md", QString()}, {"keep", true}, {"lang", s.lang}, {"label", Highlight::label(s.lang)},
                                   {"code", s.text}, {"closed", s.closed}, {"lines", int(s.text.count(u'\n') + 1)}, {"indent", 0}});
        }
    }
    return out;
}

// (a cache key's mode part: Operator's text and the same text elsewhere render differently)
static QString modeKey(bool noLinks) { return noLinks ? QStringLiteral("inert") : QStringLiteral("links"); }

QString Markdown::renderCached(const QString &markdown, int px, bool noLinks) const {
    return cached<QString>(m_prose, {QString::number(px), modeKey(noLinks), markdown}, [&] { return render(markdown, px, noLinks); }, true);
}

QString Markdown::highlight(const QString &code, const QString &lang, int lines, bool keep) const {
    return cached<QString>(m_code, {lang, QString::number(lines), code},
                           [&] { return Highlight::toHtml(code, lang, m_palette, lines); }, keep);
}

// What a kept document holds: its content and its first block's formats, and a guess at
// the memory that takes, in QChars (its text, and as much again for blocks and formats).
static Markdown::Content contentOf(const QTextDocument &doc) {
    const QTextBlock first = doc.begin();
    return {QTextDocumentFragment(&doc), first.blockFormat(), first.charFormat(), 2 * qsizetype(doc.characterCount()) + 256};
}

static QByteArray digestOf(const QString &html) { return QCryptographicHash::hash(html.toUtf8(), QCryptographicHash::Sha1); }

// (through render()'s HTML, once: the HTML import adds what the transcript has always shown,
// such as underlined links and its heading sizes)
static Markdown::Content proseContent(const QString &html) {
    QTextDocument doc;
    doc.setHtml(html);
    Markdown::Content c = contentOf(doc);
    c.digest = digestOf(html);
    return c;
}

Markdown::Content Markdown::proseDocument(const QString &markdown, int px, bool keep, bool noLinks) const {
    return cached<Content>(m_proseDocs, {QString::number(px), modeKey(noLinks), markdown},
                           [&] { return proseContent(render(markdown, px, noLinks)); }, keep);
}

Markdown::Content Markdown::codeDocument(const QString &code, const QString &lang, int lines, bool keep) const {
    return cached<Content>(m_codeDocs, {lang, QString::number(lines), code}, [&] {
        QTextDocument doc;
        Highlight::toDocument(doc, code, lang, m_palette, lines);
        return contentOf(doc); // (a folded block holds what shows)
    }, keep);
}

// What setHtml() does, with a kept document in place of HTML: the old text and its formats
// go; the target keeps its own font, margins and text width (the TextEdit's).
void Markdown::put(QTextDocument *doc, const Content &content) {
    if (!doc)
        return;
    doc->setUndoRedoEnabled(false); // (read-only text: nothing to undo, no history kept)
    QTextCursor cur(doc);
    cur.beginEditBlock();
    doc->clear();
    cur.setBlockFormat(content.block);
    cur.setBlockCharFormat(content.blockChar);
    cur.insertFragment(content.fragment);
    cur.endEditBlock();
}

int Markdown::fill(QQuickTextDocument *target, const QString &markdown, int px, bool keep, bool noLinks) const {
    QTextDocument *doc = target ? target->textDocument() : nullptr;
    if (!doc)
        return ++m_fills;
    // (another chat's new title re-renders every text: one that reads the same keeps its selection)
    const QByteArray shown = doc->property("filledWith").toByteArray();
    Content content;
    if (keep) {
        content = proseDocument(markdown, px, true, noLinks);
        if (content.digest == shown)
            return ++m_fills;
    } else {
        const QString html = render(markdown, px, noLinks);
        if (digestOf(html) == shown)
            return ++m_fills;
        content = proseContent(html);
    }
    put(doc, content);
    doc->setProperty("filledWith", content.digest);
    return ++m_fills;
}

int Markdown::fillTable(QQuickTextDocument *target, const QString &markdown, int px, int width, bool keep, bool noLinks) const {
    if (target)
        put(target->textDocument(), tableDocument(markdown, px, width, keep, noLinks));
    return ++m_fills;
}

// The document's tables, nested ones too (a table in a list item's frame).
static QList<QTextTable *> tablesIn(QTextFrame *frame) {
    QList<QTextTable *> out;
    for (QTextFrame *f : frame->childFrames()) {
        if (auto *t = qobject_cast<QTextTable *>(f))
            out << t;
        out << tablesIn(f);
    }
    return out;
}

// Every block in a table's cells: f(row, column, block).
template <typename F>
static void forEachCellBlock(QTextDocument &doc, QTextTable *t, F f) {
    for (int r = 0; r < t->rows(); ++r)
        for (int c = 0; c < t->columns(); ++c) {
            const QTextTableCell cell = t->cellAt(r, c);
            if (cell.row() != r || cell.column() != c)
                continue; // (the rest of a spanning cell)
            const QTextBlock end = cell.lastCursorPosition().block().next();
            for (QTextBlock b = cell.firstCursorPosition().block(); b.isValid() && b != end; b = b.next())
                f(r, c, b);
        }
}

// A table's cells, wherever it is shown: padded; lines a little tighter than prose and no
// paragraph spacing; the header row semibold in the strong colour; numbers in right-aligned
// columns in tabular figures, so their digits line up.
static void styleCells(QTextDocument &doc, QTextTable *t, const QColor &strong, int padX, int padY) {
    for (int r = 0; r < t->rows(); ++r)
        for (int c = 0; c < t->columns(); ++c) {
            QTextTableCell cell = t->cellAt(r, c);
            QTextTableCellFormat cf = cell.format().toTableCellFormat();
            cf.setLeftPadding(padX);
            cf.setRightPadding(padX);
            cf.setTopPadding(padY);
            cf.setBottomPadding(padY);
            cell.setFormat(cf);
        }
    QTextCursor cur(&doc);
    forEachCellBlock(doc, t, [&](int r, int, const QTextBlock &b) {
        QTextBlockFormat bf = b.blockFormat();
        bf.setTopMargin(0);
        bf.setBottomMargin(0);
        bf.setLineHeight(140, QTextBlockFormat::ProportionalHeight);
        cur.setPosition(b.position());
        cur.setBlockFormat(bf);
        if (b.length() <= 1)
            return;
        QTextCharFormat cf;
        if (r == 0) {
            cf.setFontWeight(QFont::DemiBold);
            cf.setForeground(strong);
        }
// QTextCharFormat::setFontFeatures is 6.11+; older Qt skips it and the columns
// keep proportional digits (a little ragged, nothing else changes).
#if QT_VERSION >= QT_VERSION_CHECK(6, 11, 0)
        if (r > 0 && (bf.alignment() & (Qt::AlignRight | Qt::AlignTrailing)))
            cf.setFontFeatures({{QFont::Tag("tnum"), 1}});
#endif
        if (cf.properties().isEmpty())
            return;
        cur.setPosition(b.position());
        cur.setPosition(b.position() + b.length() - 1, QTextCursor::KeepAnchor);
        cur.mergeCharFormat(cf);
    });
}

Markdown::Content Markdown::tableDocument(const QString &markdown, int px, int width, bool keep, bool noLinks) const {
    return cached<Content>(m_tableDocs, {QString::number(px), QString::number(width), modeKey(noLinks), markdown}, [&] {
        QTextDocument doc;
        QFont base;
        base.setPixelSize(px); // (as the TextEdit's: the columns are measured in it)
        doc.setDefaultFont(base);
        doc.setHtml(render(markdown, px, noLinks));
        const QList<QTextTable *> tables = tablesIn(doc.rootFrame());
        if (tables.isEmpty())
            return contentOf(doc);
        QTextTable *t = tables.first();
        // No grid and no spacing (TableBlock draws the header band and the row lines)
        QTextTableFormat tf = t->format();
        tf.setBorder(0);
        tf.setBorderStyle(QTextFrameFormat::BorderStyle_None);
        tf.setCellSpacing(0);
        tf.setCellPadding(0);
        tf.setMargin(0);
        tf.setHeaderRowCount(1);
        tf.setColumnWidthConstraints({});
        tf.clearProperty(QTextFormat::FrameWidth);
        t->setFormat(tf);
        styleCells(doc, t, QColor(m_theme->strong()), tableCellPadX, tableCellPadY);

        // Columns: measured as wide as their widest line (no wrapping) and as narrow as their
        // longest word, then sized for the width (see the header).
        const int cols = t->columns();
        auto measure = [&](qreal textWidth) {
            doc.setTextWidth(textWidth);
            QList<qreal> w(cols, 0);
            forEachCellBlock(doc, t, [&](int, int c, const QTextBlock &b) {
                w[c] = qMax(w[c], doc.documentLayout()->blockBoundingRect(b).width());
            });
            for (qreal &x : w)
                x = std::ceil(x) + 2 * tableCellPadX + 1;
            return w;
        };
        const QList<qreal> natural = measure(1e5), least = measure(1);
        const qreal wrapAt = 10 * px, cap = 22 * px;
        QList<qreal> lo(cols);
        qreal sumNatural = 0, sumLo = 0, room = 0;
        for (int c = 0; c < cols; ++c) {
            lo[c] = qMax(least[c], qMin(natural[c], wrapAt));
            sumNatural += natural[c];
            sumLo += lo[c];
            room += natural[c] - lo[c];
        }
        QList<QTextLength> constraints;
        qreal total = 0;
        for (int c = 0; c < cols; ++c) {
            qreal w;
            if (sumNatural <= width)
                w = natural[c];
            else if (sumLo <= width) // the long ones wrap, sharing out what is left
                w = std::floor(lo[c] + (room > 0 ? (natural[c] - lo[c]) * (width - sumLo) / room : 0));
            else // too wide anyway: it scrolls, and long text wraps at the cap
                w = qMax(least[c], qMin(natural[c], cap));
            constraints << QTextLength(QTextLength::FixedLength, w);
            total += w;
        }
        tf.setColumnWidthConstraints(constraints);
        t->setFormat(tf);
        doc.setTextWidth(total);
        return contentOf(doc);
    }, keep);
}

QVariantMap Markdown::tableLayout(QQuickTextDocument *target) const {
    QTextDocument *doc = target ? target->textDocument() : nullptr;
    const QList<QTextTable *> tables = doc ? tablesIn(doc->rootFrame()) : QList<QTextTable *>();
    QTextTable *t = tables.isEmpty() ? nullptr : tables.first();
    if (!t || t->rows() == 0 || t->columns() == 0)
        return {};
    qreal width = 0;
    for (const QTextLength &l : t->format().columnWidthConstraints())
        width += l.rawValue();
    QAbstractTextDocumentLayout *lay = doc->documentLayout();
    QVariantList rows;
    for (int r = 0; r < t->rows(); ++r)
        rows << lay->blockBoundingRect(t->cellAt(r, 0).firstCursorPosition().block()).top() - tableCellPadY;
    qreal bottom = 0;
    for (int c = 0; c < t->columns(); ++c)
        bottom = qMax(bottom, lay->blockBoundingRect(t->cellAt(t->rows() - 1, c).lastCursorPosition().block()).bottom());
    rows << bottom + tableCellPadY;
    return {{"width", width}, {"rows", rows}, {"end", t->cellAt(t->rows() - 1, t->columns() - 1).lastCursorPosition().position()}};
}

int Markdown::fillCode(QQuickTextDocument *target, const QString &code, const QString &lang, int lines, bool keep) const {
    if (target)
        put(target->textDocument(), codeDocument(code, lang, lines, keep));
    return ++m_fills;
}

qreal Markdown::linesHeight(QQuickTextDocument *target, int lines) const {
    QTextDocument *doc = target ? target->textDocument() : nullptr;
    if (!doc)
        return 0;
    QAbstractTextDocumentLayout *lay = doc->documentLayout();
    int before = 0; // lines above the block
    for (QTextBlock b = doc->begin(); b.isValid(); b = b.next()) {
        const QRectF box = lay->blockBoundingRect(b); // (lays the block out)
        const int count = b.layout()->lineCount();
        if (lines - before < count)
            return box.top() + b.layout()->lineAt(lines - before).y();
        before += count;
    }
    return lay->documentSize().height();
}

void Markdown::clearCaches() const {
    m_prose.clear();
    m_code.clear();
    m_proseDocs.clear();
    m_codeDocs.clear();
    m_tableDocs.clear();
    m_cacheChars = 0;
}

// Finished segments are kept, so each is rendered once. They are found by a digest of what
// they were made from (a block's code isn't held twice), and the caches are bounded by the
// memory they hold, starting over when full.
template <typename T>
T Markdown::cached(QHash<QByteArray, T> &cache, std::initializer_list<QStringView> parts, const std::function<T()> &make,
                   bool keep) const {
    QCryptographicHash hash(QCryptographicHash::Sha1);
    for (QStringView part : parts) {
        hash.addData(QByteArrayView(reinterpret_cast<const char *>(part.data()), part.size() * qsizetype(sizeof(QChar))));
        hash.addData(QByteArrayView("\x1f\0", 2));
    }
    const QByteArray key = hash.result();
    auto it = cache.constFind(key);
    if (it != cache.constEnd())
        return *it;
    const T value = make();
    if (!keep)
        return value;
    qsizetype size = key.size() / 2; // in QChars
    if constexpr (std::is_same_v<T, QString>)
        size += value.capacity();
    else
        size += value.size;
    m_cacheChars += size;
    if (m_cacheChars > 8'000'000) {
        clearCaches();
        m_cacheChars = size;
    }
    cache.insert(key, value);
    return value;
}

static bool isCodeBlock(const QTextBlock &b) {
    const QTextBlockFormat f = b.blockFormat();
    return f.hasProperty(QTextFormat::BlockCodeFence) || f.hasProperty(QTextFormat::BlockCodeLanguage);
}

QVariantMap Markdown::deepLink(const QString &href) {
    static const QStringList tabs = {"models", "connections", "operator", "web-search", "chat", "notifications",
                                     "server", "machines", "resources", "backups", "usage", "export"};
    static const QStringList sections = {"general", "image", "environment", "models", "permissions",
                                         "network", "machines", "automations", "resources", "danger"};
    // (\\A…\\z: the whole id, where "$" would let a line break after it through)
    static const QRegularExpression projectId(QStringLiteral("\\Apj_[A-Za-z0-9_-]{1,64}\\z"));
    static const QRegularExpression chatId(QStringLiteral("\\At[0-9a-z]{4,40}\\z"));
    static const QRegularExpression anyId(QStringLiteral("\\A[A-Za-z0-9][A-Za-z0-9_.:-]{0,63}\\z"));
    // the path as written: letters, digits and the ids' own marks, nothing encoded (a "%2F" is
    // no "/", a "%0A" no part of an id) and nothing else
    static const QRegularExpression plainPath(QStringLiteral("\\A[A-Za-z0-9_.:/-]+\\z"));
    if (!href.startsWith(QLatin1String("switchboard:"), Qt::CaseInsensitive) || href.size() > 20000)
        return {};
    const QUrl url(href, QUrl::StrictMode);
    if (!url.isValid() || url.scheme() != QLatin1String("switchboard") || !url.authority().isEmpty() || url.hasFragment())
        return {};
    const qsizetype pathEnd = href.indexOf(QLatin1Char('?'));
    if (!plainPath.match(href.mid(12, pathEnd < 0 ? -1 : pathEnd - 12)).hasMatch())
        return {};
    const QStringList parts = url.path().split(QLatin1Char('/'));
    const QString kind = parts.value(0);
    // (only a draft carries a query: its text)
    if (url.hasQuery() != (kind == QLatin1String("draft")))
        return {};
    if (kind == QLatin1String("settings") && parts.size() == 2 && tabs.contains(parts[1]))
        return {{"kind", kind}, {"tab", parts[1]}, {"icon", "settings"}};
    if (kind == QLatin1String("project") && parts.size() == 3 && projectId.match(parts[1]).hasMatch() && sections.contains(parts[2]))
        return {{"kind", kind}, {"id", parts[1]}, {"section", parts[2]}, {"icon", "folder-git-2"}};
    if (kind == QLatin1String("machine") && parts.size() == 2 && anyId.match(parts[1]).hasMatch())
        return {{"kind", kind}, {"id", parts[1]}, {"icon", "server"}};
    if (kind == QLatin1String("chat") && parts.size() == 2 && chatId.match(parts[1]).hasMatch())
        return {{"kind", kind}, {"id", parts[1]}, {"icon", "message-square"}};
    if (kind == QLatin1String("automation") && parts.size() == 2 && anyId.match(parts[1]).hasMatch())
        return {{"kind", kind}, {"id", parts[1]}, {"icon", "calendar-clock"}};
    if (kind == QLatin1String("draft") && parts.size() == 2 && chatId.match(parts[1]).hasMatch()) {
        // (urlencoded: a space may come as "+", a plus as %2B)
        const QString query = url.query(QUrl::FullyEncoded);
        if (query.split(QLatin1Char('&')).size() != 1 || !query.startsWith(QLatin1String("text=")))
            return {};
        QByteArray raw = query.mid(5).toLatin1();
        raw.replace('+', "%20");
        // What the user is to read before sending: the text as it will go. Nothing that hides
        // or reorders it on screen (control characters but a line break and a tab; the
        // direction overrides and isolates) comes with it.
        QString text;
        for (const QChar c : QUrl::fromPercentEncoding(raw)) {
            const char16_t u = c.unicode();
            const bool control = (c.category() == QChar::Other_Control && u != u'\n' && u != u'\t')
                                 || (u >= 0x202A && u <= 0x202E) || (u >= 0x2066 && u <= 0x2069) || u == 0x200E || u == 0x200F || u == 0x061C;
            if (!control)
                text += c;
        }
        if (text.trimmed().isEmpty())
            return {};
        return {{"kind", kind}, {"id", parts[1]}, {"text", text}, {"icon", "pencil"}};
    }
    return {};
}

// A link's spans in a parsed document, the fragments of one link joined: (start, end, href, label).
struct LinkSpan {
    int start = 0, end = 0;
    QString href, label;
};
static QList<LinkSpan> linkSpans(const QTextDocument &doc) {
    QList<LinkSpan> out;
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid() || !frag.charFormat().isAnchor() || frag.charFormat().isImageFormat())
                continue;
            const QString href = frag.charFormat().anchorHref();
            if (!out.isEmpty() && out.last().end == frag.position() && out.last().href == href) {
                out.last().end += frag.length();
                out.last().label += frag.text();
            } else {
                out.append({frag.position(), frag.position() + frag.length(), href, frag.text()});
            }
        }
    return out;
}

QVariantList Markdown::deepLinks(const QString &markdown) const {
    if (!markdown.contains(QLatin1String("switchboard:"), Qt::CaseInsensitive))
        return {};
    QTextDocument doc;
    doc.setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML));
    QVariantList out;
    QSet<QString> seen;
    for (const LinkSpan &l : linkSpans(doc)) {
        const QVariantMap d = deepLink(l.href);
        if (d.isEmpty() || seen.contains(l.href))
            continue;
        seen.insert(l.href);
        QString label = l.label.simplified();
        if (label.isEmpty() || label == l.href)
            label = d.value("kind") == "settings" ? QObject::tr("Open Settings")
                  : d.value("kind") == "project"  ? QObject::tr("Open the project's settings")
                  : d.value("kind") == "machine"  ? QObject::tr("Open the machine")
                  : d.value("kind") == "automation" ? QObject::tr("Open the automation")
                  : d.value("kind") == "draft"    ? QObject::tr("Write it in the chat") : QObject::tr("Open the chat");
        if (label.size() > 60)
            label = label.left(59) + QChar(0x2026);
        out.append(QVariantMap{{"href", l.href}, {"label", label}, {"icon", d.value("icon")}});
    }
    return out;
}

// Operator's text: a line of nothing but deep links (a list item's too) goes, as its buttons
// show them (deepLinks()). Prose segments only: code blocks and tables are split out before.
static QString withoutDeepLinkLines(const QString &markdown) {
    if (!markdown.contains(QLatin1String("switchboard:"), Qt::CaseInsensitive))
        return markdown;
    // ([label](switchboard:…), or the bare <switchboard:…>)
    static const QRegularExpression link(QStringLiteral("\\[([^\\]\\n]*)\\]\\(\\s*<?(switchboard:[^)\\s>]*)>?\\s*\\)|<(switchboard:[^>\\s]*)>"),
                                         QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression bullet(QStringLiteral("^\\s{0,3}(?:[-*+]|\\d{1,9}[.)])\\s+"));
    // (no "|": a table's row of links stays, the table whole)
    static const QRegularExpression separators(QStringLiteral("^[\\s\\x{00b7}\\x{2022}\\x{2013}\\x{2014},;-]*$"));
    QStringList kept;
    bool dropped = false;
    for (const QString &line : markdown.split(QLatin1Char('\n'))) {
        const QRegularExpressionMatch b = bullet.match(line);
        const QString body = b.hasMatch() ? line.mid(b.capturedEnd()) : line;
        QString rest;
        qsizetype at = 0;
        bool any = false, valid = true;
        for (auto it = link.globalMatch(body); it.hasNext();) {
            const QRegularExpressionMatch m = it.next();
            rest += body.mid(at, m.capturedStart() - at);
            at = m.capturedEnd();
            any = true;
            valid = valid && !Markdown::deepLink(m.hasCaptured(2) ? m.captured(2) : m.captured(3)).isEmpty();
        }
        rest += body.mid(at);
        if (any && valid && separators.match(rest).hasMatch()) {
            dropped = true;
            continue;
        }
        kept.append(line);
    }
    return dropped ? kept.join(QLatin1Char('\n')) : markdown;
}

QString Markdown::render(const QString &markdown, int px, bool noLinks) const {
    // Agent-written markdown is untrusted: raw HTML is not interpreted, and images (in any
    // markdown form) become links below, so rendering never loads anything.
    QTextDocument doc;
    QFont base;
    base.setPixelSize(px);
    doc.setDefaultFont(base);
    doc.setMarkdown(noLinks ? withoutDeepLinkLines(markdown) : markdown,
                    QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub | QTextDocument::MarkdownNoHTML));
    // What goes in once the text is styled, back to front (positions stay valid): images (a
    // link to their source, or noLinks their alt text) and noLinks a link's address after it.
    struct Edit {
        int at = 0, remove = 0;
        QString text;
        QTextCharFormat format;
    };
    QList<Edit> edits;
    QList<LinkSpan> inert; // noLinks: the links made plain text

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

        // Character styling, fragment by fragment: worked out first, then set (setting a format
        // can merge a fragment with the next, and an iterator on it would read freed memory).
        QList<std::pair<std::pair<int, int>, QTextCharFormat>> styled; // (position, length), format
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid())
                continue;
            QTextCharFormat cf = frag.charFormat();
            if (cf.isImageFormat()) { // identical images side by side share one fragment
                QTextCharFormat lf;
                QString shown;
                if (noLinks) { // its alt text, plain (or its title; else a word)
                    lf.setForeground(text);
                    shown = cf.stringProperty(QTextFormat::ImageAltText).simplified();
                    if (shown.isEmpty())
                        shown = cf.stringProperty(QTextFormat::ImageTitle).simplified();
                    if (shown.isEmpty())
                        shown = QObject::tr("image");
                } else { // a link to its source
                    const QString source = cf.toImageFormat().name();
                    lf.setAnchor(true);
                    lf.setAnchorHref(source);
                    lf.setForeground(link);
                    const QString name = QUrl(source).fileName();
                    shown = QStringLiteral("▣ ") + (name.isEmpty() ? QObject::tr("image") : name);
                }
                for (int k = 0; k < frag.length(); ++k)
                    edits.append({frag.position() + k, 1, shown, lf});
                continue;
            }
            bool deep = false;
            if (noLinks && cf.isAnchor()) { // plain text; a link's address follows it (below)
                const QString href = cf.anchorHref();
                deep = !deepLink(href).isEmpty();
                if (!deep) {
                    if (!inert.isEmpty() && inert.last().end == frag.position() && inert.last().href == href) {
                        inert.last().end += frag.length();
                        inert.last().label += frag.text();
                    } else {
                        inert.append({frag.position(), frag.position() + frag.length(), href, frag.text()});
                    }
                }
                cf.setAnchor(false);
                cf.clearProperty(QTextFormat::AnchorHref);
                cf.clearProperty(QTextFormat::AnchorName);
                cf.setFontUnderline(false);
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
            if (deep) // (a deep link's label: its button is under the text)
                cf.setForeground(strong);
            styled.append({{frag.position(), frag.length()}, cf});
        }
        for (const auto &[span, cf] : std::as_const(styled)) {
            cur.setPosition(span.first);
            cur.setPosition(span.first + span.second, QTextCursor::KeepAnchor);
            cur.setCharFormat(cf);
        }
    }
    for (const LinkSpan &l : std::as_const(inert)) {
        const QString label = l.label.trimmed();
        if (label == l.href || QStringLiteral("mailto:") + label == l.href || l.href.isEmpty())
            continue; // (the address shows already)
        QTextCharFormat af;
        af.setForeground(text);
        edits.append({l.end, 0, QStringLiteral(" (") + l.href + QLatin1Char(')'), af});
    }
    // (back to front; at one position an image is replaced before an address goes in before it)
    std::stable_sort(edits.begin(), edits.end(), [](const Edit &a, const Edit &b) { return a.at != b.at ? a.at > b.at : a.remove > b.remove; });
    for (const Edit &e : std::as_const(edits)) {
        cur.setPosition(e.at);
        cur.setPosition(e.at + e.remove, QTextCursor::KeepAnchor);
        cur.insertText(e.text, e.format);
    }
    // Tables shown in the text itself (where no TableBlock shows them: cards, panels, a table
    // in a quote): a thin single grid in the theme's line colour, padded cells, a strong
    // header, room after.
    QColor grid(m_theme->line());
    grid.setAlphaF(0.5);
    for (QTextTable *t : tablesIn(doc.rootFrame())) {
        QTextTableFormat tf = t->format();
        tf.setBorder(1);
        tf.setBorderStyle(QTextFrameFormat::BorderStyle_Solid);
        tf.setBorderBrush(grid);
        tf.setBorderCollapse(true);
        tf.setCellSpacing(0);
        tf.setCellPadding(0);
        tf.setTopMargin(2);
        tf.setBottomMargin(12);
        tf.setHeaderRowCount(1);
        t->setFormat(tf);
        styleCells(doc, t, strong, 10, 5);
    }
    linkChats(doc, px);
    colorSwatches(doc, px);
    return doc.toHtml();
}

// A hex colour in prose (#rrggbb, #rrggbbaa) or in inline code (also #rgb, #rgba) gets a swatch
// just after it, as GitHub shows one (HexColors has the rules; never in a code block or a link).
// The swatch is an image (image://swatch, drawn by SwatchProvider) after a no-break space, which
// is the room between the two and keeps them on one line (a line may break on either side of an
// image; every font has the space, where a word joiner falls back to another font, whose taller
// line would be the text's). The image is a link to "color:#rrggbb", which copies the colour
// (Backend::openLink) and has a tooltip (LinkCursor), and sits on the baseline, no taller than
// the digits: a swatch never changes its line's height.
void Markdown::colorSwatches(QTextDocument &doc, int px) const {
    if (!doc.toRawText().contains(QLatin1Char('#')))
        return;
    QColor border(m_theme->strong());
    border.setAlphaF(0.4);
    struct Swatch {
        int at; // after the colour's last digit
        QString color;
        QTextCharFormat format; // the colour's own
    };
    QList<Swatch> swatches;
    for (QTextBlock b = doc.begin(); b.isValid(); b = b.next()) {
        if (isCodeBlock(b))
            continue;
        const QString text = b.text();
        if (!text.contains(QLatin1Char('#')))
            continue;
        const QList<HexColors::Hit> prose = HexColors::find(text, HexColors::Prose);
        for (auto it = b.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid())
                continue;
            const QTextCharFormat cf = frag.charFormat();
            if (cf.isAnchor() || cf.isImageFormat())
                continue;
            const int from = frag.position() - b.position(), to = from + frag.length();
            // inline code: the span alone is what counts (its edges are a colour's edges)
            const bool code = cf.fontFixedPitch() || cf.font().fixedPitch();
            const QList<HexColors::Hit> hits = code ? HexColors::find(text, HexColors::Code, from, to) : prose;
            for (const HexColors::Hit &h : hits)
                if (h.start >= from && h.end <= to)
                    swatches.append({b.position() + h.end, h.color, cf});
        }
    }
    QTextCursor cur(&doc);
    for (auto it = swatches.crbegin(); it != swatches.crend(); ++it) { // (back to front: positions stay valid)
        const QString href = QStringLiteral("color:") + it->color;
        QTextCharFormat space = it->format; // (a code span's tint stops at its code: the swatch is beside it)
        space.clearBackground();
        QTextImageFormat image;
        image.setFont(it->format.font());
        image.setForeground(it->format.foreground());
        image.setAnchor(true);
        image.setAnchorHref(href);
        image.setName(QStringLiteral("image://swatch/") + SwatchProvider::idFor(it->color, border));
        // (as large as its text's digits: a heading's is the heading's size)
        const int size = int(std::lround(qMax(px, it->format.intProperty(QTextFormat::FontPixelSize)) * 0.8));
        image.setWidth(size);
        image.setHeight(size);
        // (AlignMiddle centres an image on the baseline: half of it would hang below the text)
        image.setVerticalAlignment(QTextCharFormat::AlignBaseline);
        cur.setPosition(it->at);
        cur.insertText(QString(QChar(QChar::Nbsp)), space);
        cur.insertImage(image);
        HexColors::cleanCopies(); // (a selection copied from it gives the text as written)
    }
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
        if (!links) {
            out += s;
            return;
        }
        // (StyledText collapses runs of spaces and drops a line's first one: those, and tabs, are kept as &nbsp;)
        static const QRegularExpression lost(QStringLiteral(" (?= )|(?<=\n) "));
        out += s.toString().toHtmlEscaped().replace(QChar(QChar::LineSeparator), QLatin1Char('\n')).replace(QLatin1Char('\t'), QLatin1String("    "))
                   .replace(lost, QStringLiteral("&nbsp;")).replace(QLatin1Char('\n'), QLatin1String("<br>"));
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

QString Markdown::linked(const QString &plain, const QVariantList &artifacts) const {
    QString out;
    qsizetype at = 0;
    for (const QVariant &v : Mentions::linksIn(plain)) {
        const QVariantMap l = v.toMap();
        const int start = l.value("start").toInt();
        out += chatLinked(plain.mid(at, start - at));
        out += QStringLiteral("<a href=\"artifact:%1\">%2</a>").arg(l.value("id").toString(), Mentions::linkName(l, artifacts).toHtmlEscaped());
        at = l.value("end").toInt();
    }
    return out + chatLinked(plain.mid(at));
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
