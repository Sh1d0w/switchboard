#include "hexcolors.h"

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QQmlEngine>
#include <QRegularExpression>
#include <cmath>
#include <mutex>

#include <QPainter>
#include <QPainterPath>

namespace HexColors {

namespace {

bool isHex(QChar c) {
    return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F');
}

bool wordChar(QChar c) { return c.isLetterOrNumber() || c == u'_'; }

int formOf(int digits) {
    switch (digits) {
    case 3: return Short;
    case 4: return ShortAlpha;
    case 6: return Long;
    case 8: return LongAlpha;
    default: return 0;
    }
}

// whether text[i] is in a URL: the run of non-space text it is in (from `from` on) has "://"
// before it, or starts with "www."
bool inUrl(QStringView text, int i, int from) {
    int s = i;
    while (s > from && !text.at(s - 1).isSpace())
        --s;
    const QStringView run = text.mid(s, i - s);
    return run.contains(u"://") || text.mid(s).startsWith(u"www.", Qt::CaseInsensitive);
}

} // namespace

namespace {

// endAt without the URL rule (to within the text)
int endOutsideUrl(QStringView text, int i, int forms, int from, int to) {
    if (i < from || i >= to || text.at(i) != u'#')
        return -1;
    if (i > from) {
        const QChar before = text.at(i - 1);
        if (wordChar(before) || before == u'/' || before == u'&' || before == u'#')
            return -1;
    }
    int e = i + 1;
    while (e < to && e - i <= 9 && isHex(text.at(e)))
        ++e;
    if (!(formOf(e - i - 1) & forms))
        return -1;
    if (e < to && wordChar(text.at(e)))
        return -1; // "#fffx", "#ff8800ff00": a word, not a colour
    return e;
}

} // namespace

int endAt(QStringView text, int i, int forms, int from, int to) {
    const int n = int(text.size());
    if (to < 0 || to > n)
        to = n;
    const int e = endOutsideUrl(text, i, forms, from, to);
    return e >= 0 && inUrl(text, i, from) ? -1 : e;
}

QList<Hit> find(QStringView text, int forms, int from, int to) {
    QList<Hit> out;
    const int n = int(text.size());
    if (to < 0 || to > n)
        to = n;
    // (the URL rule, kept as the text is read, so a long run of text with many colours is read once:
    // whether the run of non-space text i is in starts "www." or has had "://")
    bool url = text.mid(from).startsWith(u"www.", Qt::CaseInsensitive);
    for (int i = from; i < to; ++i) {
        const QChar c = text.at(i);
        if (c.isSpace()) {
            url = text.mid(i + 1).startsWith(u"www.", Qt::CaseInsensitive);
            continue;
        }
        if (c == u':' && text.mid(i).startsWith(u"://"))
            url = true;
        if (c != u'#' || url)
            continue;
        const int e = endOutsideUrl(text, i, forms, from, to);
        if (e < 0)
            continue;
        out.append({i, e, normalized(text.mid(i, e - i))});
        i = e - 1;
    }
    return out;
}

namespace {

// a fence line (up to three spaces, then ``` or ~~~): its character and length (0: none)
std::pair<QChar, int> fenceOf(QStringView line) {
    int k = 0;
    while (k < line.size() && k < 4 && line.at(k) == u' ')
        ++k;
    if (k > 3 || k >= line.size() || (line.at(k) != u'`' && line.at(k) != u'~'))
        return {QChar(), 0};
    const QChar c = line.at(k);
    int m = k;
    while (m < line.size() && line.at(m) == c)
        ++m;
    return m - k >= 3 ? std::pair{c, m - k} : std::pair{QChar(), 0};
}

int runAt(QStringView s, int i, QChar c) {
    int k = i;
    while (k < s.size() && s.at(k) == c)
        ++k;
    return k - i;
}

} // namespace

int fenceAfter(QStringView line, int state) {
    const auto [c, len] = fenceOf(line);
    if (state > 0) { // in a fence: only its closing line ends it
        const QChar open = (state & 1) ? u'~' : u'`';
        return c == open && len >= state / 2 && line.trimmed().size() == len ? 0 : state;
    }
    return len > 0 ? len * 2 + (c == u'~' ? 1 : 0) : 0;
}

QList<Hit> inPlainText(QStringView text) {
    QList<Hit> out;
    int fence = 0;
    const int n = int(text.size());
    for (int start = 0; start <= n;) {
        int end = int(text.indexOf(u'\n', start));
        if (end < 0)
            end = n;
        const int was = fence;
        fence = fenceAfter(text.mid(start, end - start), fence);
        if (was == 0 && fence == 0) {
            // prose, with code spans on the line
            const QList<Hit> prose = find(text, Prose, start, end);
            int from = start; // where the prose since the last code span starts
            const auto keep = [&](int to) {
                for (const Hit &h : prose)
                    if (h.start >= from && h.end <= to)
                        out.append(h);
            };
            for (int i = start; i < end;) {
                if (text.at(i) != u'`') {
                    ++i;
                    continue;
                }
                const int run = runAt(text, i, u'`');
                int close = -1;
                for (int k = i + run; k < end && close < 0;) {
                    const int r = runAt(text, k, u'`');
                    if (r == run)
                        close = k;
                    k += r > 0 ? r : 1;
                }
                if (close < 0) { // a lone run of backticks is text
                    i += run;
                    continue;
                }
                keep(i);
                out.append(find(text, Code, i + run, close));
                i = close + run;
                from = i;
            }
            keep(end);
        }
        start = end + 1;
    }
    return out;
}

QString normalized(QStringView hex) {
    if (!hex.startsWith(u'#'))
        return {};
    const QStringView d = hex.mid(1);
    if (!formOf(int(d.size())) || !std::all_of(d.begin(), d.end(), isHex))
        return {};
    QString out = QStringLiteral("#");
    if (d.size() <= 4) {
        for (QChar c : d)
            out += c.toLower() + QString(c.toLower());
    } else {
        out += d.toString().toLower();
    }
    return out;
}

QString parse(QStringView typed) {
    QStringView t = typed.trimmed();
    if (t.startsWith(u'#'))
        t = t.mid(1);
    if (t.isEmpty() || t.startsWith(u'#'))
        return {};
    return normalized(QString(u'#' + t.toString()));
}

QColor toColor(QStringView color) {
    const QString c = normalized(color);
    if (c.isEmpty())
        return {};
    QColor q(c.left(7));
    if (c.size() == 9)
        q.setAlpha(c.mid(7, 2).toInt(nullptr, 16));
    return q;
}

QString withoutSwatches(QString text) {
    // (a copy has the no-break space as a space)
    text.remove(QString(QChar(u' ')) + QChar(QChar::ObjectReplacementCharacter));
    text.remove(QString(QChar(QChar::Nbsp)) + QChar(QChar::ObjectReplacementCharacter));
    text.remove(QChar(QChar::ObjectReplacementCharacter));
    return text;
}

namespace {
// What the clipboard (or the selection) holds, cleaned of swatches when the app put it there.
void clean(QClipboard *board, QClipboard::Mode mode) {
    // only what the app put there (another app's copy is left alone, and not even read); the
    // offscreen and minimal platforms keep the clipboard in the process and own nothing
    static const bool shared = !QStringList({"offscreen", "minimal"}).contains(QGuiApplication::platformName());
    if (shared && (mode == QClipboard::Clipboard ? !board->ownsClipboard() : !board->ownsSelection()))
        return;
    const QMimeData *held = board->mimeData(mode);
    // (what this wrote is done: read again, its last space could pass for a swatch's room)
    static const QString cleaned = QStringLiteral("application/x-switchboard-clean-copy");
    if (!held || !held->hasHtml() || held->hasFormat(cleaned))
        return;
    QString text = held->text();
    QString html = held->html();
    // a selection that ends between a colour and its swatch has the room alone, as its last
    // character: a no-break space in the HTML (a space in the text) straight after a colour's
    // last digit (a no-break space the message has itself there comes after the swatch)
    static const QRegularExpression room(QStringLiteral("(?:&nbsp;|&#160;|\\x{a0})((?:</[a-z]+>|\\s|<!--EndFragment-->)*)$"));
    const QRegularExpressionMatch last = room.match(html);
    bool afterColor = false;
    if (last.hasMatch() && text.endsWith(u' '))
        for (int i = int(text.size()) - 2; i >= qMax(0, int(text.size()) - 10) && !afterColor; --i)
            afterColor = text[i] == u'#' && endAt(text, i, Code, 0, int(text.size()) - 1) == text.size() - 1;
    // (only a copy from a message with swatches, or one that ends at a swatch's room: anything
    // else stays as it is, and what is written below changes the clipboard once, not again)
    if (!afterColor && !html.contains(u"image://swatch/"))
        return;
    if (afterColor) {
        text.chop(1);
        html.replace(last.capturedStart(), last.capturedLength(), last.captured(1));
    }
    text = withoutSwatches(text);
    auto *out = new QMimeData;
    // (its text and HTML are written below, cleaned; a platform lists the text under several names,
    // "text/plain;charset=utf-8" on Wayland, which other apps read first: none is carried over as
    // it was, nor the OpenDocument form, which has the swatches as pictures)
    for (const QString &f : held->formats())
        if (!f.startsWith(u"text/plain") && !f.startsWith(u"text/html") && !f.contains(u"opendocument"))
            out->setData(f, held->data(f));
    out->setData(cleaned, QByteArrayLiteral("1"));
    out->setText(text);
    {
        // (the swatch's <img> and the no-break space before it, past the tags between the two)
        static const QRegularExpression img(QStringLiteral("(?:&nbsp;|&#160;|\\x{a0})?((?:</?(?:span|a)\\b[^>]*>)*)<img[^>]*src=\"image://swatch/[^>]*>"));
        out->setHtml(html.replace(img, QStringLiteral("\\1")));
    }
    board->setMimeData(out, mode);
}
} // namespace

void cleanCopies() {
    static std::once_flag once;
    std::call_once(once, [] {
        QMetaObject::invokeMethod(qApp, [] { // (on the app's thread: the clipboard is its)
            QClipboard *board = QGuiApplication::clipboard();
            // queued: the copy that changed it is finished first
            QObject::connect(board, &QClipboard::changed, board, [board](QClipboard::Mode mode) {
                if (mode != QClipboard::FindBuffer)
                    clean(board, mode);
            }, Qt::QueuedConnection);
        });
    });
}

QString cssOf(QStringView color) {
    const QColor c = toColor(color);
    if (!c.isValid())
        return {};
    if (c.alpha() == 255)
        return QStringLiteral("rgb(%1, %2, %3)").arg(c.red()).arg(c.green()).arg(c.blue());
    // (the alpha as CSS writes it: up to two decimals, no trailing zeros)
    QString a = QString::number(c.alpha() / 255.0, 'f', 2);
    while (a.endsWith(u'0'))
        a.chop(1);
    if (a.endsWith(u'.'))
        a.chop(1);
    return QStringLiteral("rgba(%1, %2, %3, %4)").arg(c.red()).arg(c.green()).arg(c.blue()).arg(a);
}

} // namespace HexColors

void HexColorTools::registerType() {
    qmlRegisterSingletonType<HexColorTools>("Switchboard", 1, 0, "HexColors", [](QQmlEngine *, QJSEngine *) -> QObject * { return new HexColorTools; });
}

QStringList HexColorTools::remembered(const QStringList &recent, const QString &color) {
    const QString c = HexColors::normalized(color);
    QStringList out;
    if (!c.isEmpty())
        out << c;
    for (const QString &r : recent) {
        const QString n = HexColors::normalized(r);
        if (!n.isEmpty() && !out.contains(n))
            out << n;
        if (out.size() >= 8)
            break;
    }
    return out;
}

QStringList HexColorTools::remember(const QStringList &recent, const QString &color) const { return remembered(recent, color); }

QString SwatchProvider::idFor(const QString &color, const QColor &border) {
    return HexColors::normalized(color).mid(1) + u'/' + border.name(QColor::HexArgb).mid(1);
}

QImage SwatchProvider::draw(const QString &id, QSize px) {
    QImage img(px, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    const QColor fill = HexColors::toColor(QString(u'#' + id.section(u'/', 0, 0)));
    if (!fill.isValid())
        return img;
    QColor border(QString(u'#' + id.section(u'/', 1, 1)));
    if (!border.isValid())
        border = QColor(128, 128, 128, 140);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing);
    const qreal s = std::min(px.width(), px.height());
    const qreal line = std::max<qreal>(1, s / 14); // a hairline at the size it is shown
    const QRectF r(line / 2, line / 2, s - line, s - line);
    const qreal radius = s * 0.24;
    QPainterPath shape;
    shape.addRoundedRect(r, radius, radius);
    if (fill.alpha() < 255) { // see-through: over a checkerboard, as image editors show it
        p.save();
        p.setClipPath(shape);
        p.fillRect(r, QColor(255, 255, 255));
        const qreal cell = std::max<qreal>(2, s / 4);
        for (int y = 0; y * cell < s; ++y)
            for (int x = 0; x * cell < s; ++x)
                if ((x + y) % 2)
                    p.fillRect(QRectF(x * cell, y * cell, cell, cell), QColor(204, 204, 204));
        p.restore();
    }
    p.setPen(QPen(border, line));
    p.setBrush(fill);
    p.drawPath(shape);
    return img;
}

QImage SwatchProvider::requestImage(const QString &id, QSize *size, const QSize &requestedSize) {
    const QSize px = requestedSize.isValid() && !requestedSize.isEmpty() ? requestedSize : QSize(48, 48);
    if (size)
        *size = px;
    return draw(id, px);
}

// ---- colours apart (Storage's segments) ----

namespace {
struct Lab { double L, a, b; };
Lab toLab(const QColor &c) {
    const auto lin = [](double u) { return u <= 0.04045 ? u / 12.92 : std::pow((u + 0.055) / 1.055, 2.4); };
    const double r = lin(c.redF()), g = lin(c.greenF()), b = lin(c.blueF());
    const double x = (0.4124 * r + 0.3576 * g + 0.1805 * b) / 0.95047, y = 0.2126 * r + 0.7152 * g + 0.0722 * b,
                 z = (0.0193 * r + 0.1192 * g + 0.9505 * b) / 1.08883;
    const auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16.0 / 116; };
    return {116 * f(y) - 16, 500 * (f(x) - f(y)), 200 * (f(y) - f(z))};
}
constexpr double deg = M_PI / 180;
QColor mixed(const QColor &a, const QColor &b, double t) {
    return QColor::fromRgbF(float(a.redF() + (b.redF() - a.redF()) * t), float(a.greenF() + (b.greenF() - a.greenF()) * t),
                            float(a.blueF() + (b.blueF() - a.blueF()) * t));
}
// the first candidate at least min from every colour to avoid, else the farthest from its nearest
int pickApart(const QList<QColor> &cands, const QList<QColor> &avoid, double min) {
    int best = 0;
    double bestD = -1;
    for (int i = 0; i < cands.size(); ++i) {
        double d = 1e9;
        for (const QColor &x : avoid)
            d = std::min(d, HexColors::deltaE2000(cands[i], x));
        if (d >= min)
            return i;
        if (d > bestD)
            best = i, bestD = d;
    }
    return best;
}
} // namespace

double HexColors::deltaE2000(const QColor &c1, const QColor &c2) {
    const Lab p = toLab(c1), q = toLab(c2);
    return deltaE2000Lab(p.L, p.a, p.b, q.L, q.a, q.b);
}

double HexColors::deltaE2000Lab(double L1, double A1, double B1, double L2, double A2, double B2) {
    const Lab p{L1, A1, B1}, q{L2, A2, B2};
    const double C1 = std::hypot(p.a, p.b), C2 = std::hypot(q.a, q.b), Cb = (C1 + C2) / 2;
    const double G = 0.5 * (1 - std::sqrt(std::pow(Cb, 7) / (std::pow(Cb, 7) + std::pow(25.0, 7))));
    const double a1 = (1 + G) * p.a, a2 = (1 + G) * q.a;
    const double C1p = std::hypot(a1, p.b), C2p = std::hypot(a2, q.b);
    const auto hue = [](double b, double a) { const double h = std::atan2(b, a) / deg; return h < 0 ? h + 360 : h; };
    const double h1 = hue(p.b, a1), h2 = hue(q.b, a2);
    const double dL = q.L - p.L, dC = C2p - C1p;
    double dh = h2 - h1;
    if (C1p * C2p == 0) dh = 0;
    else if (dh > 180) dh -= 360;
    else if (dh < -180) dh += 360;
    const double dH = 2 * std::sqrt(C1p * C2p) * std::sin(dh / 2 * deg);
    const double Lb = (p.L + q.L) / 2, Cbp = (C1p + C2p) / 2;
    double hb;
    if (C1p * C2p == 0) hb = h1 + h2;
    else if (std::abs(h1 - h2) <= 180) hb = (h1 + h2) / 2;
    else if (h1 + h2 < 360) hb = (h1 + h2 + 360) / 2;
    else hb = (h1 + h2 - 360) / 2;
    const double T = 1 - 0.17 * std::cos((hb - 30) * deg) + 0.24 * std::cos(2 * hb * deg) + 0.32 * std::cos((3 * hb + 6) * deg) - 0.20 * std::cos((4 * hb - 63) * deg);
    const double dTheta = 30 * std::exp(-std::pow((hb - 275) / 25, 2));
    const double RC = 2 * std::sqrt(std::pow(Cbp, 7) / (std::pow(Cbp, 7) + std::pow(25.0, 7)));
    const double SL = 1 + 0.015 * std::pow(Lb - 50, 2) / std::sqrt(20 + std::pow(Lb - 50, 2)), SC = 1 + 0.045 * Cbp, SH = 1 + 0.015 * Cbp * T;
    const double RT = -std::sin(2 * dTheta * deg) * RC;
    return std::sqrt(std::pow(dL / SL, 2) + std::pow(dC / SC, 2) + std::pow(dH / SH, 2) + RT * (dC / SC) * (dH / SH));
}

HexColors::StorageTints HexColors::storageTints(const Palette &p) {
    const QColor black(0, 0, 0);
    const QList<QColor> later{mixed(p.green, black, 0.35), mixed(p.yellow, black, 0.35)};
    const QList<QColor> docker = QList<QColor>{mixed(p.red, p.cyan, 0.25)} + later;
    const QList<QColor> android = QList<QColor>{mixed(p.yellow, p.red, 0.5)} + later;
    // the other segments: Images (the accent), Build cache, Projects, Chats, Other, and the rest of the disk
    QList<QColor> others{p.accent, p.magenta, p.cyan, p.green, p.yellow, p.muted};
    StorageTints t;
    t.dockerPick = pickApart(docker, others, storageMinDelta);
    t.docker = docker[t.dockerPick];
    others << t.docker;
    t.androidPick = pickApart(android, others, storageMinDelta);
    t.android = android[t.androidPick];
    others << t.android;
    const QList<QColor> browser{mixed(p.cyan, p.green, 0.5), mixed(p.magenta, black, 0.35), mixed(p.cyan, black, 0.4)};
    t.browserPick = pickApart(browser, others, storageMinDelta);
    t.browser = browser[t.browserPick];
    return t;
}

QVariantMap HexColorTools::storageTints(const QVariantMap &palette) const {
    const auto c = [&](const char *k) {
        const QVariant v = palette.value(k);
        return v.canConvert<QColor>() && v.value<QColor>().isValid() ? v.value<QColor>() : QColor(v.toString());
    };
    const auto t = HexColors::storageTints({c("accent"), c("red"), c("green"), c("yellow"), c("cyan"), c("magenta"), c("muted")});
    return {{"docker", t.docker}, {"android", t.android}, {"browser", t.browser}};
}
