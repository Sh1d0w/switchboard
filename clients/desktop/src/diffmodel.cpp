#include "diffmodel.h"

#include <QRegularExpression>

QVector<DiffModel::Row> DiffModel::parse(const QString &patch) {
    static const QRegularExpression hunkRe(QStringLiteral(R"(^@@ -(\d+)(?:,\d+)? \+(\d+)(?:,\d+)? @@ ?(.*)$)"));
    QVector<Row> out;
    if (patch.isEmpty())
        return out;
    int o = 0, n = 0;
    bool inHunk = false;
    const QStringList lines = patch.split('\n');
    for (const QString &l : lines) {
        if (l.startsWith(QLatin1String("@@"))) {
            const auto m = hunkRe.match(l);
            if (!m.hasMatch()) {
                inHunk = false;
                continue;
            }
            o = std::max(1, m.captured(1).toInt());
            n = std::max(1, m.captured(2).toInt());
            inHunk = true;
            out.append({QStringLiteral("hunk"), l, 0, 0});
            continue;
        }
        if (!inHunk || l.isEmpty())
            continue;
        const QChar c = l.at(0);
        const QString text = l.mid(1);
        if (c == ' ')
            out.append({QStringLiteral("ctx"), text, o++, n++});
        else if (c == '-')
            out.append({QStringLiteral("del"), text, o++, 0});
        else if (c == '+')
            out.append({QStringLiteral("add"), text, 0, n++});
        else if (c == '\\')
            out.append({QStringLiteral("meta"), l.mid(2), 0, 0});
    }
    int h = -1, oi = 0, ni = 0;
    for (Row &r : out) {
        if (r.kind == "hunk") {
            ++h;
            oi = ni = 0;
        }
        r.hunk = h;
        if (r.kind == "ctx" || r.kind == "del")
            r.oldIndex = oi++;
        if (r.kind == "ctx" || r.kind == "add")
            r.newIndex = ni++;
    }
    return out;
}

QStringList DiffModel::sideHunks(const QString &side) const {
    QList<QStringList> hunks;
    for (const Row &r : m_rows) {
        if (r.kind == "hunk")
            hunks.append(QStringList());
        else if (!hunks.isEmpty() && (side == "old" ? r.oldIndex >= 0 : r.newIndex >= 0))
            hunks.last() << r.text;
    }
    QStringList out;
    for (const QStringList &h : hunks)
        out << h.join('\n');
    return out;
}

void DiffModel::setPatch(const QString &patch) {
    if (patch == m_patch && !(patch.isEmpty() && !m_rows.isEmpty()))
        return;
    emit aboutToReset();
    m_patch = patch;
    m_rows = parse(patch);
    m_variant.clear();
    m_variant.reserve(m_rows.size());
    for (const Row &r : m_rows)
        m_variant.append(QVariantMap{{"kind", r.kind}, {"text", r.text}, {"old", r.oldLine}, {"new", r.newLine},
                                    {"h", r.hunk}, {"oi", r.oldIndex}, {"ni", r.newIndex}});
    emit rowsChanged();
}

bool DiffModel::commentable(int row) const {
    if (row < 0 || row >= m_rows.size())
        return false;
    const QString &k = m_rows[row].kind;
    return k == "add" || k == "del" || k == "ctx";
}

QVariantMap DiffModel::anchor(int from, int to) const {
    if (from > to)
        std::swap(from, to);
    from = std::max(0, from);
    to = std::min<int>(to, m_rows.size() - 1);
    // the side of the last commentable row (the box opens under it)
    int last = to;
    while (last >= from && !commentable(last))
        --last;
    if (last < from)
        return {};
    const QString side = m_rows[last].kind == "del" ? QStringLiteral("old") : QStringLiteral("new");
    auto lineOf = [&](int i) { return commentable(i) ? (side == "old" ? m_rows[i].oldLine : m_rows[i].newLine) : 0; };
    // The range is the side's consecutive lines up to the last row: within a hunk they are
    // numbered without gaps; across hunks they aren't, so it starts after the last gap.
    int end = lineOf(last), start = end, row = last;
    QStringList code{m_rows[last].text};
    for (int i = last - 1; i >= from; --i) {
        const int l = lineOf(i);
        if (l == 0)
            continue;
        if (l != start - 1)
            break;
        start = l;
        code.prepend(m_rows[i].text);
    }
    return {{"side", side}, {"line_start", start}, {"line_end", end}, {"snippet", code.join('\n')}, {"row", row}};
}

int DiffModel::rowFor(const QString &side, int line) const {
    if (line <= 0)
        return -1;
    for (int i = 0; i < m_rows.size(); ++i) {
        const Row &r = m_rows[i];
        if ((side == "old" ? r.oldLine : r.newLine) == line)
            return i;
    }
    return -1;
}

int DiffModel::nextHunk(int row, int step) const {
    for (int i = row + step; i >= 0 && i < m_rows.size(); i += step)
        if (m_rows[i].kind == "hunk")
            return i;
    return -1;
}
