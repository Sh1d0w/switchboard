#include "videoreview.h"
#include "mentions.h"

#include <QRegularExpression>
#include <QStringList>
#include <cmath>

namespace {

qint64 milli(double v) { return std::isfinite(v) ? qint64(std::llround(v * 1000.0)) : 0; }

// thousandths as the file writes a number: no trailing zeros, no point for a whole one
QString num(qint64 m) {
    const bool neg = m < 0;
    const qint64 a = neg ? -m : m;
    QString s = QString::number(a / 1000);
    if (const qint64 frac = a % 1000) {
        QString f = QStringLiteral("%1").arg(frac, 3, 10, QLatin1Char('0'));
        while (f.endsWith(QLatin1Char('0')))
            f.chop(1);
        s += QLatin1Char('.') + f;
    }
    return neg ? QLatin1Char('-') + s : s;
}

// a percentage of the frame from thousandths, half up
qint64 pct(qint64 m) { return (m + 5) / 10; }

QString str(const QString &s) {
    QString out;
    out.reserve(s.size() + 2);
    out += QLatin1Char('"');
    for (qsizetype i = 0; i < s.size(); ++i) {
        const QChar c = s.at(i);
        const ushort u = c.unicode();
        if (c == QLatin1Char('"'))
            out += QStringLiteral("\\\"");
        else if (c == QLatin1Char('\\'))
            out += QStringLiteral("\\\\");
        else if (u == '\n')
            out += QStringLiteral("\\n");
        else if (u == '\r')
            out += QStringLiteral("\\r");
        else if (u == '\t')
            out += QStringLiteral("\\t");
        else if (u == '\b')
            out += QStringLiteral("\\b");
        else if (u == '\f')
            out += QStringLiteral("\\f");
        else if (u < 0x20)
            out += QStringLiteral("\\u%1").arg(u, 4, 16, QLatin1Char('0'));
        else if (c.isHighSurrogate() && i + 1 < s.size() && s.at(i + 1).isLowSurrogate()) {
            out += c;
            out += s.at(++i);
        } else if (c.isSurrogate()) // (a half of a pair alone: as JavaScript's JSON.stringify writes it)
            out += QStringLiteral("\\u%1").arg(u, 4, 16, QLatin1Char('0'));
        else
            out += c;
    }
    out += QLatin1Char('"');
    return out;
}

// a list of n numbers (fractions), each finite; empty when it isn't one
QList<double> numbers(const QVariant &v, int n) {
    const QVariantList l = v.toList();
    if (l.size() != n)
        return {};
    QList<double> out;
    for (const QVariant &x : l) {
        bool ok = false;
        const double d = x.toDouble(&ok);
        if (!ok || !std::isfinite(d))
            return {};
        out << d;
    }
    return out;
}

qint64 frac(double v) { return std::clamp<qint64>(milli(v), 0, 1000); }

QVariant fracs(std::initializer_list<qint64> ms) {
    QVariantList out;
    for (qint64 m : ms)
        out << double(m) / 1000.0;
    return out;
}

QString pair(const QVariant &v) {
    const QVariantList l = v.toList();
    QStringList parts;
    for (const QVariant &x : l)
        parts << num(milli(x.toDouble()));
    return QLatin1Char('[') + parts.join(QLatin1Char(',')) + QLatin1Char(']');
}

QString orNull(const QVariant &v) { return v.isNull() || !v.isValid() ? QStringLiteral("null") : pair(v); }

} // namespace

namespace VideoReview {

QString clock(double seconds) {
    const qint64 ms = std::max<qint64>(0, milli(seconds));
    const qint64 tenths = (ms + 50) / 100;
    auto two = [](qint64 n) { return QStringLiteral("%1").arg(n, 2, 10, QLatin1Char('0')); };
    if (tenths < 36000)
        return QString::number(tenths / 600) + QLatin1Char(':') + two(tenths % 600 / 10) + QLatin1Char('.') + QString::number(tenths % 10);
    const qint64 s = (ms + 500) / 1000;
    return QString::number(s / 3600) + QLatin1Char(':') + two(s % 3600 / 60) + QLatin1Char(':') + two(s % 60);
}

QVariantMap cleanNote(const QVariantMap &note, int n, double duration, double fps) {
    const qint64 end = std::max<qint64>(0, milli(duration));
    // a time on the frame grid (frame k starts at k / fps), in milliseconds
    auto grid = [fps](double t) { return fps > 0 && std::isfinite(t) ? milli(std::round(t * fps) / fps) : milli(t); };
    const qint64 at = std::clamp<qint64>(grid(note.value("at").toDouble()), 0, end);
    QVariant to;
    if (note.contains("to") && !note.value("to").isNull()) {
        bool ok = false;
        const double t = note.value("to").toDouble(&ok);
        const qint64 tm = ok ? std::clamp<qint64>(grid(t), 0, end) : -1;
        if (tm > at)
            to = double(tm) / 1000.0;
    }
    QString shape = note.value("shape").toString();
    QVariant box, tail, tip, point;
    if (shape == "box" || shape == "circle") {
        const QList<double> b = numbers(note.value("box"), 4);
        if (b.isEmpty()) {
            shape.clear();
        } else {
            const qint64 x = frac(b[0]), y = frac(b[1]);
            const qint64 w = std::clamp<qint64>(milli(b[2]), 0, 1000 - x), h = std::clamp<qint64>(milli(b[3]), 0, 1000 - y);
            box = fracs({x, y, w, h});
        }
    } else if (shape == "arrow") {
        const QList<double> a = numbers(note.value("tail"), 2), b = numbers(note.value("tip"), 2);
        if (a.isEmpty() || b.isEmpty()) {
            shape.clear();
        } else {
            tail = fracs({frac(a[0]), frac(a[1])});
            tip = fracs({frac(b[0]), frac(b[1])});
        }
    } else if (shape == "point") {
        const QList<double> p = numbers(note.value("point"), 2);
        if (p.isEmpty())
            shape.clear();
        else
            point = fracs({frac(p[0]), frac(p[1])});
    } else {
        shape.clear();
    }
    QString text = note.value("text").toString();
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n")).replace(QLatin1Char('\r'), QLatin1Char('\n'));
    text = text.trimmed();
    if (text.size() > maxNoteChars) {
        text.truncate(maxNoteChars);
        if (text.back().isHighSurrogate())
            text.chop(1);
    }
    return {{"n", n}, {"at", double(at) / 1000.0}, {"to", to}, {"shape", shape.isEmpty() ? QVariant() : QVariant(shape)},
            {"box", box}, {"tail", tail}, {"tip", tip}, {"point", point}, {"text", text}};
}

QVariantList cleanNotes(const QVariantList &notes, double duration, double fps) {
    QVariantList out;
    for (const QVariant &v : notes) {
        if (out.size() >= maxNotes)
            break;
        const QVariantMap c = cleanNote(v.toMap(), int(out.size()) + 1, duration, fps);
        if (!c.value("text").toString().isEmpty())
            out << c;
    }
    return out;
}

QString fileName(const QString &artifactId, int version) {
    static const QRegularExpression unsafe(QStringLiteral("[^A-Za-z0-9]"));
    QString id = artifactId;
    if (id.startsWith(QLatin1String("ar_")))
        id.remove(0, 3);
    id.remove(unsafe);
    return QStringLiteral("review-%1-v%2.sbnotes.json").arg(id.left(8)).arg(std::max(1, version));
}

QByteArray notesJson(const QVariantMap &meta, const QVariantList &notes) {
    QString out = QStringLiteral("{\"sbnotes\":1,\"artifact\":") + str(meta.value("artifact").toString())
                  + QStringLiteral(",\"version\":") + QString::number(meta.value("version").toInt())
                  + QStringLiteral(",\"title\":") + str(meta.value("title").toString())
                  + QStringLiteral(",\"duration\":") + num(milli(meta.value("duration").toDouble()))
                  + QStringLiteral(",\"width\":") + QString::number(meta.value("width").toInt())
                  + QStringLiteral(",\"height\":") + QString::number(meta.value("height").toInt())
                  + QStringLiteral(",\"fps\":") + num(milli(meta.value("fps").toDouble()))
                  + QStringLiteral(",\"notes\":[");
    bool first = true;
    for (const QVariant &v : notes) {
        const QVariantMap n = v.toMap();
        if (!first)
            out += QLatin1Char(',');
        first = false;
        const QVariant to = n.value("to"), shape = n.value("shape");
        out += QStringLiteral("{\"n\":") + QString::number(n.value("n").toInt())
               + QStringLiteral(",\"at\":") + num(milli(n.value("at").toDouble()))
               + QStringLiteral(",\"to\":") + (to.isNull() || !to.isValid() ? QStringLiteral("null") : num(milli(to.toDouble())))
               + QStringLiteral(",\"shape\":") + (shape.isNull() || !shape.isValid() ? QStringLiteral("null") : str(shape.toString()))
               + QStringLiteral(",\"box\":") + orNull(n.value("box"))
               + QStringLiteral(",\"tail\":") + orNull(n.value("tail"))
               + QStringLiteral(",\"tip\":") + orNull(n.value("tip"))
               + QStringLiteral(",\"point\":") + orNull(n.value("point"))
               + QStringLiteral(",\"text\":") + str(n.value("text").toString()) + QLatin1Char('}');
    }
    out += QStringLiteral("]}");
    return out.toUtf8();
}

QString shapeWords(const QVariantMap &note) {
    const QString shape = note.value("shape").toString();
    auto at = [](const QVariant &v, int i) { return std::clamp<qint64>(milli(v.toList().value(i).toDouble()), 0, 1000); };
    const QString dash = QStringLiteral("–");
    if (shape == "box" || shape == "circle") {
        const QVariant b = note.value("box");
        const qint64 x = at(b, 0), y = at(b, 1), w = at(b, 2), h = at(b, 3);
        return (shape == "box" ? QStringLiteral("box around the area ") : QStringLiteral("circle around the area "))
               + QString::number(pct(x)) + dash + QString::number(pct(std::min<qint64>(1000, x + w))) + QStringLiteral("% from the left, ")
               + QString::number(pct(y)) + dash + QString::number(pct(std::min<qint64>(1000, y + h))) + QStringLiteral("% from the top");
    }
    if (shape == "arrow")
        return QStringLiteral("arrow pointing at %1% from the left, %2% from the top").arg(pct(at(note.value("tip"), 0))).arg(pct(at(note.value("tip"), 1)));
    if (shape == "point")
        return QStringLiteral("the point %1% from the left, %2% from the top").arg(pct(at(note.value("point"), 0))).arg(pct(at(note.value("point"), 1)));
    return {};
}

QString message(const QVariantMap &meta, const QVariantList &notes) {
    const QString id = meta.value("artifact").toString();
    const int version = std::max(1, meta.value("version").toInt());
    const qsizetype count = notes.size();
    QStringList lines;
    // (joined, not .arg() after .arg(): a title may hold "%2")
    lines << QStringLiteral("Review of ") + Mentions::linkFor(meta.value("title").toString(), id) + QStringLiteral(" v") + QString::number(version)
                 + QStringLiteral(": ") + QString::number(count) + (count == 1 ? QStringLiteral(" change") : QStringLiteral(" changes"));
    lines << QString();
    for (const QVariant &v : notes) {
        const QVariantMap n = v.toMap();
        const QString number = QString::number(n.value("n").toInt()) + QStringLiteral(". ");
        const QVariant to = n.value("to");
        QString head = to.isNull() || !to.isValid()
                           ? QStringLiteral("At ") + clock(n.value("at").toDouble())
                           : QStringLiteral("From ") + clock(n.value("at").toDouble()) + QStringLiteral(" to ") + clock(to.toDouble());
        if (const QString words = shapeWords(n); !words.isEmpty())
            head += QStringLiteral(", ") + words;
        lines << number + head + QLatin1Char(':');
        const QString indent(number.size(), QLatin1Char(' '));
        for (const QString &l : n.value("text").toString().split(QLatin1Char('\n')))
            lines << (l.isEmpty() ? QString() : indent + l);
    }
    lines << QString();
    lines << QStringLiteral("The notes are in the attached ") + fileName(id, version)
                 + QStringLiteral(": switchboard_video with action \"notes\" reads it and shows each frame.");
    return lines.join(QLatin1Char('\n'));
}

} // namespace VideoReview
