#include "mentions.h"

#include <QHash>
#include <QQuickTextDocument>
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

bool wordChar(QChar c) { return c.isLetterOrNumber() || c == QLatin1Char('_'); }

// some place of token in text where it is whole, -1 when none
int wholeAt(const QString &text, const QString &token, int from = 0) {
    for (int i = text.indexOf(token, from); i >= 0; i = text.indexOf(token, i + 1))
        if (Mentions::holds(text, token, i))
            return i;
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
    rehighlight();
}

void Mentions::setKnown(const QStringList &k) {
    if (k == m_known)
        return;
    m_known = k;
    emit lookChanged();
    rehighlight();
}

void Mentions::setCheckKnown(bool on) {
    if (on == m_checkKnown)
        return;
    m_checkKnown = on;
    emit lookChanged();
    rehighlight();
}

void Mentions::setColor(QColor &slot, const QColor &c) {
    if (slot == c)
        return;
    slot = c;
    emit lookChanged();
    rehighlight();
}

void Mentions::changed(const QVariantList &tokens) {
    if (tokens == m_tokens)
        return;
    m_tokens = tokens;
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
    changed({});
    rehighlight();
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
            QTimer::singleShot(0, this, [this] { rehighlight(); });
        return;
    }
    m_stash.clear();
    if (!m_pending.isEmpty()) { // mentions given before their text: placed once it's there
        const QVariantList given = m_tokens + m_pending;
        setMentions(given);
        m_pending.clear();
        return;
    }
    if (m_tokens.isEmpty())
        return;
    const QVariantList next = follow(was, now, hint, m_tokens);
    const bool dropped = next.size() < m_tokens.size();
    changed(next);
    if (dropped) // (the edit's own block is coloured again anyway; a token beside it may not be)
        QTimer::singleShot(0, this, [this] { rehighlight(); });
}

void Mentions::highlightBlock(const QString &text) {
    if (m_tokens.isEmpty())
        return;
    const int pos = currentBlock().position();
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

QVariantMap Mentions::queryAt(const QString &text, int cursor) {
    const QVariantMap none{{"at", -1}, {"query", QString()}};
    if (cursor <= 0 || cursor > text.size())
        return none;
    int at = -1;
    for (int i = cursor - 1; i >= 0 && cursor - 1 - i <= MaxQuery; --i) {
        const QChar c = text.at(i);
        if (c == QLatin1Char('\n') || c == QChar::ParagraphSeparator || c == QChar::LineSeparator)
            return none;
        if (c == QLatin1Char('@')) {
            at = i;
            break;
        }
    }
    if (at < 0)
        return none;
    const QString query = text.mid(at + 1, cursor - at - 1);
    if (!query.isEmpty() && query.at(0).isSpace()) // "@ " is just an at sign
        return none;
    if (at > 0) {
        const QChar before = text.at(at - 1);
        static const QString opens = QStringLiteral("([{\"'“‘«");
        if (!before.isSpace() && !opens.contains(before))
            return none; // e.g. an address: name@host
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

QString Mentions::tokenFor(const QString &label, const QString &account, bool collides) {
    return QLatin1Char('@') + label + (collides && !account.isEmpty() ? QStringLiteral(" · ") + account : QString());
}

QString Mentions::labelOf(const QVariantMap &model) {
    const QString label = model.value("caps").toMap().value("label").toString().section(QStringLiteral(": "), -1).simplified();
    return label.isEmpty() ? model.value("name").toString() : label;
}

bool Mentions::holds(const QString &text, const QString &token, int start) {
    const int end = start + int(token.size());
    if (token.isEmpty() || start < 0 || end > text.size() || QStringView(text).mid(start, token.size()) != token)
        return false;
    if (start > 0 && wordChar(text.at(start - 1)))
        return false; // run into: "x@Opus"
    if (end < text.size()) {
        const QChar after = text.at(end);
        if (wordChar(after))
            return false; // "@Opus 5.5x"
        if ((after == QLatin1Char('.') || after == QLatin1Char(',')) && end + 1 < text.size() && text.at(end + 1).isDigit())
            return false; // "@Opus 5" in "@Opus 5.5"
    }
    return true;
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

QVariantList Mentions::follow(const QString &oldText, const QString &newText, int hint, const QVariantList &tokens) {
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
    const int oldEnd = oldLen - suffix, delta = newLen - oldLen;
    const bool same = oldText == newText;
    QVariantList out;
    for (const auto &v : tokens) {
        QVariantMap t = v.toMap();
        const QString text = t.value("text").toString();
        int s = t.value("start").toInt();
        const int e = s + int(text.size());
        if (!same) {
            if (e <= start) {
                // before the edit: stays
            } else if (s >= oldEnd) {
                s += delta; // after it: moves with the text
            } else {
                continue; // the edit is in it
            }
        }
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

QVariantList Mentions::rowsFor(const QVariantList &models, const QVariantList &providers, const QString &query, int cap) {
    QStringList words = query.toLower().split(QLatin1Char(' '), Qt::SkipEmptyParts);
    words.removeAll(QStringLiteral("·"));
    // which accounts have a model of each label: a label on two of them gets the account in its token
    QHash<QString, QSet<QString>> accountsOf;
    for (const auto &v : models) {
        const QVariantMap m = v.toMap();
        accountsOf[labelOf(m).toLower()].insert(m.value("provider_id").toString());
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
            const QString hay = (label + QLatin1Char(' ') + name + QLatin1Char(' ') + account).toLower();
            if (!std::all_of(words.begin(), words.end(), [&](const QString &w) { return hay.contains(w); }))
                continue;
            // what can't run an agent (as the server sees it: no tools, or an embedding model)
            const QVariant tools = m.value("caps").toMap().value("tools");
            QString reason;
            if (name.contains(QLatin1String("embed"), Qt::CaseInsensitive))
                reason = tr("embedding model");
            else if (tools.isValid() && !tools.isNull() && !tools.toBool())
                reason = tr("can't use tools");
            out << QVariantMap{{"id", m.value("id")}, {"provider_id", pid}, {"provider", account}, {"kind", p.value("kind")},
                               {"label", label}, {"name", name}, {"token", tokenFor(label, account, accountsOf.value(label.toLower()).size() > 1)},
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
    return q;
}
