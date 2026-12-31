#include "mentions.h"

#include "hexcolors.h"

#include <QFontMetricsF>
#include <QHash>
#include <QQuickTextDocument>
#include <QRegularExpression>
#include <QSet>
#include <QTextBlock>
#include <QTextCharFormat>
#include <QTextDocument>
#include <QTimer>

#include <algorithm>

namespace {

constexpr int MaxQuery = 40;

int startOf(const QVariant &t) { return t.toMap().value("start", -1).toInt(); }
QString textOf(const QVariant &t) { return t.toMap().value("text").toString(); }

constexpr int MaxToken = 120; // code points: the server refuses a longer one

// (by code point, and only Nd digits: the server and Android see "²" the same way)
bool digit(char32_t c) { return QChar::category(c) == QChar::Number_DecimalDigit; }
bool wordChar(char32_t c) { return QChar::isLetter(c) || digit(c) || c == U'_'; }

// the code point at i, or the one that ends before it (0 at the text's ends)
char32_t pointAt(const QString &t, qsizetype i) {
    if (i < 0 || i >= t.size())
        return 0;
    if (t.at(i).isHighSurrogate() && i + 1 < t.size() && t.at(i + 1).isLowSurrogate())
        return QChar::surrogateToUcs4(t.at(i), t.at(i + 1));
    return t.at(i).unicode();
}
char32_t pointBefore(const QString &t, qsizetype i) {
    return pointAt(t, i > 1 && t.at(i - 1).isLowSurrogate() && t.at(i - 2).isHighSurrogate() ? i - 2 : i - 1);
}

qsizetype points(const QString &s) { return s.toUcs4().size(); }

// s in at most n code points, "…" for what's cut
QString clip(const QString &s, qsizetype n) {
    const QList<uint> all = s.toUcs4();
    if (all.size() <= n)
        return s;
    QString cut;
    for (qsizetype i = 0; i < n - 1; ++i)
        cut += QChar::fromUcs4(all.at(i));
    while (cut.endsWith(QLatin1Char(' ')))
        cut.chop(1);
    return cut + QChar(0x2026);
}

// FNV-1a, 32 bits: which model a cut token means
QString hashOf(const QString &id) {
    quint32 h = 0x811c9dc5;
    for (const char c : id.toUtf8())
        h = (h ^ uchar(c)) * 0x01000193;
    return QStringLiteral("%1").arg(h, 8, 16, QLatin1Char('0'));
}

// some place of token in text where it is whole, -1 when none
int wholeAt(const QString &text, const QString &token, int from = 0) {
    for (int i = text.indexOf(token, from); i >= 0; i = text.indexOf(token, i + 1))
        if (Mentions::holds(text, token, i))
            return i;
    return -1;
}

// [Title](artifact:<id>) (core artifactLinkRe): the title, the id
const QRegularExpression &linkRe() {
    static const QRegularExpression re(QStringLiteral(R"(\[([^\]\n]{0,300})\]\(artifact:(?://)?(ar_[0-9a-f]{10})/?\))"),
                                        QRegularExpression::CaseInsensitiveOption);
    return re;
}

// a place after an edit: -1 when the edit is in [s, e)
int moved(const Mentions::Edit &ed, int s, int e) {
    if (e <= ed.start)
        return s; // before the edit: stays
    if (s >= ed.oldEnd)
        return s + ed.delta; // after it: moves with the text
    return -1;
}

} // namespace

Mentions::Mentions(QObject *parent) : QSyntaxHighlighter(parent) {}

void Mentions::setQuickDocument(QQuickTextDocument *doc) {
    if (doc == m_quick)
        return;
    m_quick = doc;
    setTextDocument(doc ? doc->textDocument() : nullptr);
    emit documentChanged();
}

void Mentions::setTextDocument(QTextDocument *doc) {
    if (m_doc)
        disconnect(m_doc, nullptr, this, nullptr);
    m_doc = doc;
    m_text = doc ? doc->toPlainText() : QString();
    findSwatches();
    // (before the highlighter's own: the tokens have moved by the time it colours the edit)
    if (doc)
        connect(doc, &QTextDocument::contentsChange, this, &Mentions::contentsChange);
    QSyntaxHighlighter::setDocument(doc);
    if (doc && !m_tokens.isEmpty())
        setMentions(m_tokens); // (given before the document: placed now)
}

void Mentions::setMentions(const QVariantList &given) {
    QVariantList next;
    if (!m_doc) {
        next = given;
    } else {
        QVariantList rest;
        QList<QPair<int, int>> taken;
        for (const auto &v : given) {
            const int s = startOf(v);
            const QString t = textOf(v);
            if (t.isEmpty())
                continue;
            if (s >= 0 && holds(m_text, t, s)) {
                next << QVariantMap{{"model_id", v.toMap().value("model_id")}, {"text", t}, {"start", s}};
                taken << qMakePair(s, s + int(t.size()));
            } else {
                rest << v;
            }
        }
        QSet<QString> found;
        for (const auto &v : locate(m_text, rest)) {
            const int s = startOf(v), e = s + int(textOf(v).size());
            if (std::none_of(taken.begin(), taken.end(), [&](const QPair<int, int> &r) { return s < r.second && r.first < e; })) {
                next << v;
                found.insert(textOf(v));
            }
        }
        // not in the text (yet: a text box gets its text after this): tried again when it changes
        m_pending.clear();
        for (const auto &v : rest)
            if (!found.contains(textOf(v)))
                m_pending << v;
        std::sort(next.begin(), next.end(), [](const QVariant &a, const QVariant &b) { return startOf(a) < startOf(b); });
    }
    changed(next);
    scheduleRehighlight();
}

void Mentions::setKnown(const QStringList &k) {
    if (k == m_known)
        return;
    m_known = k;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setCheckKnown(bool on) {
    if (on == m_checkKnown)
        return;
    m_checkKnown = on;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setColor(QColor &slot, const QColor &c) {
    if (slot == c)
        return;
    slot = c;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setArtifactLinks(bool on) {
    if (on == m_artifactLinks)
        return;
    m_artifactLinks = on;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setLinkChips(bool on) {
    if (on == m_linkChips)
        return;
    m_linkChips = on;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setChipGap(qreal gap) {
    if (qFuzzyCompare(gap, m_chipGap))
        return;
    m_chipGap = gap;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setSwatches(bool on) {
    if (on == m_swatches)
        return;
    m_swatches = on;
    findSwatches();
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::setSwatchRoom(qreal room) {
    if (qFuzzyCompare(room, m_swatchRoom))
        return;
    m_swatchRoom = room;
    emit lookChanged();
    scheduleRehighlight();
}

void Mentions::findSwatches() {
    QVariantList next;
    if (m_swatches && m_doc && m_text.contains(QLatin1Char('#'))) {
        QVariantList taken = m_tokens; // (a colour in a token or an artifact link is part of it)
        if (m_artifactLinks)
            for (const auto &v : linksIn(m_text)) {
                const QVariantMap l = v.toMap();
                const int s = l.value("start").toInt();
                taken << QVariantMap{{"text", m_text.mid(s, l.value("end").toInt() - s)}, {"start", s}};
            }
        for (const HexColors::Hit &h : HexColors::inPlainText(m_text)) {
            if (std::any_of(taken.begin(), taken.end(), [&](const QVariant &t) { return h.start < startOf(t) + int(textOf(t).size()) && startOf(t) < h.end; }))
                continue;
            next << QVariantMap{{"start", h.start}, {"end", h.end}, {"color", h.color}};
        }
    }
    if (next == m_swatchList)
        return;
    m_swatchList = next;
    emit swatchesChanged();
}

void Mentions::changed(const QVariantList &tokens) {
    if (tokens == m_tokens)
        return;
    m_tokens = tokens;
    findSwatches(); // (a colour inside a token has none)
    emit mentionsChanged();
}

bool Mentions::isGone(const QString &modelId) const { return m_checkKnown && !m_known.contains(modelId); }

void Mentions::add(const QString &modelId, const QString &text, int start) {
    if (m_doc && m_doc->toPlainText() != m_text)
        contentsChange(-1, 0, 0); // (catch up first)
    if (!holds(m_text, text, start))
        return;
    QVariantList next;
    for (const auto &v : m_tokens) { // (one it overlaps can't hold any more)
        const int s = startOf(v), e = s + int(textOf(v).size());
        if (!(s < start + text.size() && start < e))
            next << v;
    }
    next << QVariantMap{{"model_id", modelId}, {"text", text}, {"start", start}};
    std::sort(next.begin(), next.end(), [](const QVariant &a, const QVariant &b) { return startOf(a) < startOf(b); });
    changed(next);
    rehighlight();
}

void Mentions::clear() {
    m_stash.clear();
    m_pending.clear();
    m_dropped.clear();
    changed({});
    scheduleRehighlight();
}

void Mentions::contentsChange(int position, int removed, int /*added*/) {
    if (!m_doc)
        return;
    const QString now = m_doc->toPlainText();
    if (now == m_text) // (a highlighter's repaint reports the text as changed, unchanged)
        return;
    // the whole text set at once (setText): where it changed is found from the texts alone
    const int hint = position < 0 || (position == 0 && removed >= m_text.size()) ? -1 : position;
    const QString was = m_text;
    m_text = now;
    findSwatches(); // (before the highlighter colours the edit with them)
    // Setting the whole text empties the document first: the tokens it held wait for the
    // next change (the new text) to be found in it, rather than being dropped on the way.
    if (now.isEmpty()) {
        if (!m_tokens.isEmpty()) {
            m_stash = m_tokens;
            m_stashText = was;
        }
        changed({});
        return;
    }
    if (!m_stash.isEmpty() && was.isEmpty()) {
        const QVariantList back = follow(m_stashText, now, -1, m_stash);
        m_stash.clear();
        m_stashText.clear();
        changed(back);
        if (!back.isEmpty())
            scheduleRehighlight();
        return;
    }
    m_stash.clear();
    if (!m_pending.isEmpty()) { // mentions given before their text: placed once it's there
        const QVariantList given = m_tokens + m_pending;
        setMentions(given);
        m_pending.clear();
        return;
    }
    if (m_tokens.isEmpty() && m_dropped.isEmpty())
        return;
    const Edit ed = editOf(was, now, hint);
    QVariantList next;
    QVariantList dropped; // this edit's
    for (const auto &v : m_tokens) {
        QVariantMap t = v.toMap();
        const QString text = t.value("text").toString();
        const int s = moved(ed, t.value("start").toInt(), t.value("start").toInt() + int(text.size()));
        if (s >= 0 && holds(now, text, s)) {
            t.insert("start", s);
            next << t;
        } else {
            dropped << t; // (at its place before the edit: an undo puts the text back there)
        }
    }
    // Tokens dropped earlier come back when an edit makes them whole again where they were
    // (undo, redo): the history moves with edits around it.
    QVariantList history;
    for (const auto &v : m_dropped) {
        QVariantMap t = v.toMap();
        const QString text = t.value("text").toString();
        const int was = t.value("start").toInt();
        const int s = moved(ed, was, was + int(text.size()));
        if (s >= 0)
            t.insert("start", s);
        // (the token's own text put back where it was is an insertion at its start, which would
        // otherwise move it along: that place first)
        int at = t.value("start").toInt();
        if (ed.start == was && holds(now, text, was))
            at = was;
        const int end = at + int(text.size());
        const bool free = std::none_of(next.begin(), next.end(), [&](const QVariant &o) {
            return at < startOf(o) + int(textOf(o).size()) && startOf(o) < end;
        });
        if (holds(now, text, at) && free) {
            t.insert("start", at);
            next << t;
        } else {
            history << t;
        }
    }
    history += dropped;
    while (history.size() > 20)
        history.removeFirst();
    m_dropped = history;
    std::sort(next.begin(), next.end(), [](const QVariant &a, const QVariant &b) { return startOf(a) < startOf(b); });
    const bool changedSet = next.size() != m_tokens.size() || !dropped.isEmpty();
    changed(next);
    if (changedSet) // (the edit's own block is coloured again anyway; a token beside it may not be)
        scheduleRehighlight();
}

void Mentions::scheduleRehighlight() {
    if (m_rehighlightQueued)
        return;
    m_rehighlightQueued = true;
    QTimer::singleShot(0, this, [this] {
        m_rehighlightQueued = false;
        rehighlight();
    });
}

void Mentions::highlightBlock(const QString &text) {
    if (m_artifactLinks && text.contains(QLatin1String("](artifact:"), Qt::CaseInsensitive)) { // (a link is on one line: in one block)
        QTextCharFormat title, rest;
        title.setForeground(m_tint);
        title.setBackground(m_fill);
        title.setFontWeight(QFont::Medium);
        rest.setForeground(m_linkMuted);
        // as chips: "[" is see-through and wide enough for the kind's icon, "]" see-through (the
        // chip's right edge), and "(artifact:…)" too small to take room. All of it is still
        // text: selecting and copying give the link as typed.
        QTextCharFormat open = title, close = title, gone;
        open.setForeground(Qt::transparent);
        open.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        open.setFontLetterSpacing(m_chipGap);
        close.setForeground(Qt::transparent);
        gone.setForeground(Qt::transparent);
        gone.setProperty(QTextFormat::FontPixelSize, 1);
        gone.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        QFont tiny = document() ? document()->defaultFont() : QFont();
        tiny.setPixelSize(1);
        const QFontMetricsF tinyMetrics(tiny);
        for (const auto &v : linksIn(text)) {
            const QVariantMap l = v.toMap();
            const int s = l.value("start").toInt(), t = l.value("titleEnd").toInt(), e = l.value("end").toInt();
            if (!m_linkChips) {
                setFormat(s, t - s, title);
                setFormat(t, e - t, rest);
                continue;
            }
            setFormat(s, 1, open);
            setFormat(s + 1, t - s - 2, title);
            setFormat(t - 1, 1, close);
            // (at one pixel it would still be some ten pixels wide: each letter is drawn back
            // by its own width, so the run adds up to none)
            gone.setFontLetterSpacing(-tinyMetrics.horizontalAdvance(text.mid(t, e - t)) / (e - t));
            setFormat(t, e - t, gone);
        }
        if (m_linkChips && !m_chipsMovedQueued) { // (once the colouring is laid out)
            m_chipsMovedQueued = true;
            QTimer::singleShot(0, this, [this] {
                m_chipsMovedQueued = false;
                emit chipsMoved();
            });
        }
    }
    const int pos = currentBlock().position();
    if (m_swatches) {
        // the fence state goes from line to line: a fence opened or closed colours the lines after it again
        setCurrentBlockState(HexColors::fenceAfter(text, std::max(0, previousBlockState())));
        QTextCharFormat room;
        room.setFontLetterSpacingType(QFont::AbsoluteSpacing);
        room.setFontLetterSpacing(m_swatchRoom);
        bool any = false;
        for (const auto &v : std::as_const(m_swatchList)) {
            const int last = v.toMap().value("end").toInt() - 1 - pos;
            if (last < 0 || last >= text.size())
                continue;
            setFormat(last, 1, room);
            any = true;
        }
        if (any && !m_swatchesMovedQueued) { // (once the colouring is laid out)
            m_swatchesMovedQueued = true;
            QTimer::singleShot(0, this, [this] {
                m_swatchesMovedQueued = false;
                emit swatchesMoved();
            });
        }
    }
    if (m_tokens.isEmpty())
        return;
    for (const auto &v : m_tokens) {
        const QVariantMap t = v.toMap();
        const int s = t.value("start").toInt() - pos, e = s + int(t.value("text").toString().size());
        if (e <= 0 || s >= text.size())
            continue;
        QTextCharFormat f;
        if (isGone(t.value("model_id").toString())) {
            f.setForeground(m_goneTint);
            if (m_goneFill.alpha() > 0)
                f.setBackground(m_goneFill);
            if (m_goneUnderline.alpha() > 0) {
                f.setUnderlineStyle(QTextCharFormat::WaveUnderline);
                f.setUnderlineColor(m_goneUnderline);
            }
        } else {
            f.setForeground(m_tint);
            f.setBackground(m_fill);
            f.setFontWeight(QFont::Medium);
        }
        setFormat(std::max(0, s), std::min(int(text.size()), e) - std::max(0, s), f);
    }
}

// ---------- pure helpers ----------

QVariantMap Mentions::queryAt(const QString &text, int cursor, QChar trigger) {
    const QVariantMap none{{"at", -1}, {"query", QString()}};
    if (cursor <= 0 || cursor > text.size())
        return none;
    int at = -1;
    for (int i = cursor - 1; i >= 0 && cursor - 1 - i <= MaxQuery; --i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\n') || c == QChar::ParagraphSeparator || c == QChar::LineSeparator)
            return none;
        if (c == trigger) {
            at = i;
            break;
        }
    }
    if (at < 0)
        return none;
    const QString query = text.mid(at + 1, cursor - at - 1);
    if (!query.isEmpty() && query.at(0).isSpace()) // "@ " is just an at sign ("# " a heading)
        return none;
    if (at > 0) {
        const QChar before = text.at(at - 1);
        static const QString opens = QStringLiteral("([{\"'“‘«");
        if (!before.isSpace() && !opens.contains(before))
            return none; // e.g. an address: name@host (a#b, ##)
    }
    if (text.left(at).count(QStringLiteral("```")) % 2 == 1)
        return none; // in a code fence
    const int lineStart = int(text.lastIndexOf(QLatin1Char('\n'), at - 1)) + 1;
    QString line = text.mid(lineStart, at - lineStart);
    line.remove(QStringLiteral("```"));
    if (line.count(QLatin1Char('`')) % 2 == 1)
        return none; // in a `code span`
    return {{"at", at}, {"query", query}};
}

QString Mentions::tokenFor(const QString &modelId, const QString &label, const QString &account, bool collides, const QString &name) {
    const auto onAccount = [&](const QString &a) { return collides && !a.isEmpty() ? QStringLiteral(" · ") + a : QString(); };
    const QString full = QLatin1Char('@') + label + (name.isEmpty() ? QString() : QStringLiteral(" (") + name + QLatin1Char(')')) + onAccount(account);
    if (points(full) <= MaxToken)
        return full;
    const QString tail = QStringLiteral(" (") + hashOf(modelId) + QLatin1Char(')') + onAccount(clip(account, 40));
    return QLatin1Char('@') + clip(label, MaxToken - 1 - points(tail)) + tail;
}

QString Mentions::labelOf(const QVariantMap &model) {
    const QVariantMap caps = model.value("caps").toMap();
    // the user's own display name, whole and as the server keeps it: a ": " in it is theirs
    if (const QString own = caps.value("label_user").toString(); !own.isEmpty())
        return own;
    const QString label = caps.value("label").toString().section(QStringLiteral(": "), -1).simplified();
    return label.isEmpty() ? model.value("name").toString() : label;
}

bool Mentions::holds(const QString &text, const QString &token, int start) {
    const int end = start + int(token.size());
    if (token.isEmpty() || start < 0 || end > text.size() || QStringView(text).mid(start, token.size()) != token)
        return false;
    if (wordChar(pointBefore(text, start)))
        return false; // run into: "x@Opus"
    const char32_t after = pointAt(text, end), next = pointAt(text, end + 1);
    if (wordChar(after))
        return false; // "@Opus 5.5x"
    if (after == U'.' || after == U'-' || after == U'/' || after == U':')
        return !wordChar(next); // "@Opus 5" in "@Opus 5.5" or "@Opus 5-mini"
    return !(after == U',' && digit(next));
}

QVariantList Mentions::locate(const QString &text, const QVariantList &mentions) {
    QList<QPair<QString, QVariant>> byText; // text -> model id, each text once
    QSet<QString> seen;
    for (const auto &v : mentions) {
        const QString t = textOf(v);
        if (t.isEmpty() || seen.contains(t))
            continue;
        seen.insert(t);
        byText << qMakePair(t, v.toMap().value("model_id"));
    }
    std::stable_sort(byText.begin(), byText.end(), [](const auto &a, const auto &b) { return a.first.size() > b.first.size(); });
    QList<QPair<int, int>> taken;
    QVariantList out;
    for (const auto &[t, id] : byText)
        for (int i = text.indexOf(t); i >= 0; i = text.indexOf(t, i + 1)) {
            const int e = i + int(t.size());
            if (!holds(text, t, i) || std::any_of(taken.begin(), taken.end(), [&](const QPair<int, int> &r) { return i < r.second && r.first < e; }))
                continue;
            taken << qMakePair(i, e);
            out << QVariantMap{{"model_id", id}, {"text", t}, {"start", i}};
        }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) { return startOf(a) < startOf(b); });
    return out;
}

Mentions::Edit Mentions::editOf(const QString &oldText, const QString &newText, int hint) {
    const int oldLen = int(oldText.size()), newLen = int(newText.size());
    int prefix = 0;
    const int most = std::min(oldLen, newLen);
    while (prefix < most && oldText.at(prefix) == newText.at(prefix))
        ++prefix;
    // where the edit starts: the document says (typing "@" before "@ab" is at the first @,
    // though the texts alone would put it after it)
    const int start = hint >= 0 ? std::min(hint, prefix) : prefix;
    int suffix = 0;
    const int room = std::min(oldLen, newLen) - start;
    while (suffix < room && oldText.at(oldLen - 1 - suffix) == newText.at(newLen - 1 - suffix))
        ++suffix;
    return {start, oldLen - suffix, newLen - oldLen};
}

QVariantList Mentions::follow(const QString &oldText, const QString &newText, int hint, const QVariantList &tokens) {
    const bool same = oldText == newText;
    const Edit ed = editOf(oldText, newText, hint);
    QVariantList out;
    for (const auto &v : tokens) {
        QVariantMap t = v.toMap();
        const QString text = t.value("text").toString();
        int s = t.value("start").toInt();
        if (!same && (s = moved(ed, s, s + int(text.size()))) < 0)
            continue; // the edit is in it
        if (!holds(newText, text, s))
            continue;
        t.insert("start", s);
        out << t;
    }
    return out;
}

QVariantMap Mentions::deleteRangeFor(const QVariantList &tokens, int cursor, int selStart, int selEnd, bool backward) {
    int from = std::min(selStart, selEnd), to = std::max(selStart, selEnd);
    bool touched = false;
    if (from != to) {
        for (const auto &v : tokens) {
            const int s = startOf(v), e = s + int(textOf(v).size());
            if (s < to && from < e) {
                touched = true;
                from = std::min(from, s);
                to = std::max(to, e);
            }
        }
    } else {
        for (const auto &v : tokens) {
            const int s = startOf(v), e = s + int(textOf(v).size());
            if (backward ? (s < cursor && cursor <= e) : (s <= cursor && cursor < e)) {
                touched = true;
                from = s;
                to = e;
                break;
            }
        }
    }
    if (!touched)
        return {{"start", -1}, {"end", -1}};
    return {{"start", from}, {"end", to}};
}

QVariantList Mentions::payloadFor(const QString &text, const QVariantList &tokens) {
    QVariantList out;
    QSet<QString> seen;
    for (const auto &v : tokens) {
        const QString t = textOf(v);
        if (t.isEmpty() || seen.contains(t) || wholeAt(text, t) < 0)
            continue;
        seen.insert(t);
        out << QVariantMap{{"model_id", v.toMap().value("model_id")}, {"text", t}};
    }
    return out;
}

QStringList Mentions::wordsOf(const QString &query) {
    QStringList words = query.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    words.removeAll(QStringLiteral("·"));
    return words;
}

int Mentions::matchRank(const QString &text, const QStringList &words) {
    const QString hay = text.toLower();
    bool starts = true;
    for (const QString &w : words) {
        int i = int(hay.indexOf(w));
        if (i < 0)
            return -1;
        bool atStart = false;
        for (; i >= 0 && !atStart; i = int(hay.indexOf(w, i + 1)))
            atStart = i == 0 || !hay.at(i - 1).isLetterOrNumber();
        starts = starts && atStart;
    }
    if (hay.startsWith(words.join(QLatin1Char(' '))))
        return 0;
    return starts ? 1 : 2;
}

QVariantList Mentions::rowsFor(const QVariantList &models, const QVariantList &providers, const QString &query, int cap) {
    const QStringList words = wordsOf(query);
    // which accounts have a model of each label: a label on two of them gets the account in its token
    // and how many models of one account share a label: those get their name in it too
    QHash<QString, QSet<QString>> accountsOf;
    QHash<QString, int> inAccount; // provider id + "\n" + label -> models
    for (const auto &v : models) {
        const QVariantMap m = v.toMap();
        const QString label = labelOf(m).toLower(), pid = m.value("provider_id").toString();
        accountsOf[label].insert(pid);
        ++inAccount[pid + QLatin1Char('\n') + label];
    }
    QVariantList out;
    for (const auto &pv : providers) {
        const QVariantMap p = pv.toMap();
        const QString pid = p.value("id").toString(), account = p.value("name").toString();
        for (const auto &v : models) {
            const QVariantMap m = v.toMap();
            if (m.value("provider_id").toString() != pid)
                continue;
            const QString label = labelOf(m), name = m.value("name").toString();
            if (matchRank(label + QLatin1Char(' ') + name + QLatin1Char(' ') + account, words) < 0)
                continue;
            // what can't run an agent (as the server sees it: no tools, or an embedding model)
            const QVariant tools = m.value("caps").toMap().value("tools");
            QString reason;
            if (name.contains(QLatin1String("embed"), Qt::CaseInsensitive))
                reason = tr("embedding model");
            else if (tools.isValid() && !tools.isNull() && !tools.toBool())
                reason = tr("can't use tools");
            out << QVariantMap{{"id", m.value("id")}, {"provider_id", pid}, {"provider", account}, {"kind", p.value("kind")},
                               {"label", label}, {"name", name},
                               {"token", tokenFor(m.value("id").toString(), label, account, accountsOf.value(label.toLower()).size() > 1,
                                                  inAccount.value(pid + QLatin1Char('\n') + label.toLower()) > 1 ? name : QString())},
                               {"usable", reason.isEmpty()}, {"reason", reason}};
            if (out.size() >= cap)
                return out;
        }
    }
    return out;
}

QVariantMap Mentions::query(const QString &text, int cursor) const {
    QVariantMap q = queryAt(text, cursor);
    const int at = q.value("at").toInt();
    if (at < 0)
        return q;
    for (const auto &v : m_tokens) { // (a token's own @: it's made already)
        const int s = startOf(v), e = s + int(textOf(v).size());
        if (at >= s && at < e)
            return {{"at", -1}, {"query", QString()}};
    }
    for (const auto &v : linksIn(text)) // (an @ in an artifact's title)
        if (at >= v.toMap().value("start").toInt() && at < v.toMap().value("end").toInt())
            return {{"at", -1}, {"query", QString()}};
    return q;
}

QVariantMap Mentions::refQuery(const QString &text, int cursor) const {
    const QVariantMap q = queryAt(text, cursor, QLatin1Char('#'));
    const int at = q.value("at").toInt();
    if (at < 0)
        return q;
    // "#12": an issue's number, never a reference. A query of digits alone opens nothing, so
    // Enter sends it whatever the titles hold ("Phase 1"); with a letter in it, it opens.
    const QString typed = q.value("query").toString().simplified();
    if (!typed.isEmpty() && std::all_of(typed.begin(), typed.end(), [](QChar c) { return c.isDigit() || c == QLatin1Char(' '); }))
        return {{"at", -1}, {"query", QString()}};
    for (const auto &v : linksIn(text)) // (a "#" in a link put in already)
        if (at >= v.toMap().value("start").toInt() && at < v.toMap().value("end").toInt())
            return {{"at", -1}, {"query", QString()}};
    for (const auto &v : m_tokens) // (one in an @model token)
        if (at >= startOf(v) && at < startOf(v) + int(textOf(v).size()))
            return {{"at", -1}, {"query", QString()}};
    return q;
}

QString Mentions::linkAt(int position) const {
    for (const auto &v : linksIn(m_text)) {
        const QVariantMap l = v.toMap();
        if (position >= l.value("start").toInt() && position < l.value("end").toInt())
            return l.value("id").toString();
    }
    return {};
}

QVariantMap Mentions::deleteRange(int cursor, int selStart, int selEnd, bool backward) const {
    if (!m_artifactLinks)
        return deleteRangeFor(m_tokens, cursor, selStart, selEnd, backward);
    QVariantList all = m_tokens;
    for (const auto &v : linksIn(m_text)) {
        const QVariantMap l = v.toMap();
        const int s = l.value("start").toInt();
        all << QVariantMap{{"text", m_text.mid(s, l.value("end").toInt() - s)}, {"start", s}};
    }
    return deleteRangeFor(all, cursor, selStart, selEnd, backward);
}

// ---------- artifact links ----------

QVariantList Mentions::linksIn(const QString &text) {
    QVariantList out;
    if (!text.contains(QLatin1String("](artifact:"), Qt::CaseInsensitive))
        return out;
    auto it = linkRe().globalMatch(text);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out << QVariantMap{{"id", m.captured(2).toLower()}, {"title", m.captured(1)}, {"start", int(m.capturedStart(0))},
                           {"titleEnd", int(m.capturedEnd(1)) + 1}, {"end", int(m.capturedEnd(0))}};
    }
    return out;
}

QString Mentions::linkFor(const QString &title, const QString &id) {
    // (white space as JavaScript's \s, as the canvas comment and Android flatten it)
    static const QRegularExpression space(QStringLiteral("[\\t\\n\\x{000B}\\f\\r \\x{00A0}\\x{1680}\\x{2000}-\\x{200A}\\x{2028}\\x{2029}\\x{202F}\\x{205F}\\x{3000}\\x{FEFF}]+"));
    QString t = title;
    t.replace(QLatin1Char('['), QLatin1Char('(')).replace(QLatin1Char(']'), QLatin1Char(')')).replace(space, QStringLiteral(" "));
    while (t.startsWith(QLatin1Char(' ')))
        t.remove(0, 1);
    while (t.endsWith(QLatin1Char(' ')))
        t.chop(1);
    if (t.size() > 120) {
        t = t.left(119);
        if (t.back().isHighSurrogate()) // (never half of a character outside the BMP)
            t.chop(1);
        t = t.trimmed() + QStringLiteral("…");
    }
    return QLatin1Char('[') + (t.isEmpty() ? id : t) + QStringLiteral("](artifact:") + id + QLatin1Char(')');
}

QString Mentions::linkName(const QVariantMap &link, const QVariantList &artifacts) {
    const QString id = link.value("id").toString();
    QString title;
    for (const QVariant &a : artifacts)
        if (const QVariantMap m = a.toMap(); m.value("id").toString() == id) {
            title = m.value("title").toString().simplified();
            break;
        }
    if (title.isEmpty())
        title = link.value("title").toString().simplified();
    return title.isEmpty() ? id : title;
}

QString Mentions::named(const QString &text, const QVariantList &artifacts) {
    QString out;
    qsizetype at = 0;
    for (const QVariant &v : linksIn(text)) {
        const QVariantMap l = v.toMap();
        out += QStringView(text).mid(at, l.value("start").toInt() - at);
        out += linkName(l, artifacts);
        at = l.value("end").toInt();
    }
    return out + QStringView(text).mid(at);
}

QVariantList Mentions::artifactRowsFor(const QVariantList &artifacts, const QString &query, int cap) {
    const QStringList words = wordsOf(query);
    // ranked and ordered first, on what each row needs for that alone; the rows themselves (and
    // their links) are made only for the ones shown: a project can hold a thousand artifacts,
    // and this runs on every keystroke
    struct Hit {
        int rank;
        qint64 updated;
        qsizetype index;
    };
    QList<Hit> hits;
    hits.reserve(artifacts.size());
    for (qsizetype i = 0; i < artifacts.size(); ++i) {
        const QVariantMap a = artifacts.at(i).toMap();
        if (a.value("id").toString().isEmpty())
            continue;
        const int rank = matchRank(a.value("title").toString().simplified(), words); // (the title as the row shows it)
        if (rank >= 0)
            hits.append(Hit{rank, a.value("updated").toLongLong(), i});
    }
    std::stable_sort(hits.begin(), hits.end(), [](const Hit &x, const Hit &y) {
        return x.rank != y.rank ? x.rank < y.rank : x.updated > y.updated;
    });
    QVariantList out;
    for (const Hit &h : std::as_const(hits)) {
        if (out.size() >= cap)
            break;
        const QVariantMap a = artifacts.at(h.index).toMap();
        const QString id = a.value("id").toString(), title = a.value("title").toString(), shown = title.simplified();
        out << QVariantMap{{"id", id}, {"title", shown.isEmpty() ? id : shown}, {"kind", a.value("kind")},
                           {"version", a.value("version")}, {"updated", a.value("updated")}, {"link", linkFor(title, id)}, {"rank", h.rank}};
    }
    return out;
}
