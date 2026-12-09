#pragma once

#include <QColor>
#include <QList>
#include <QObject>
#include <QQuickImageProvider>
#include <QString>
#include <QStringView>
#include <QVariantMap>

// Hex colours written in text ("#ff8800"): which ones count, where they are, and the colour
// each one means. The composer and the transcript show a small swatch with each one, and the
// "@color" picker writes one (switchboard-core: docs/site/reference/client-contract.md,
// "Hex colours"). Android has the same rules and the same test cases (HexColors.kt).
//
// A colour is "#" and 3, 4, 6 or 8 hex digits (#rgb, #rgba, #rrggbb, #rrggbbaa), which forms
// count depending on where it is written. It never follows a letter, digit, "_", "/", "&" or
// "#" (a#fff, path/#fff, &#123456;, ##fff), is never followed by one of those word characters
// (#ff8800ff00, #fffx), and is never part of a URL (the run of non-space text it is in has
// "://" before it, or starts with "www.").
namespace HexColors {

enum Form {
    Short = 1,      // #rgb
    ShortAlpha = 2, // #rgba
    Long = 4,       // #rrggbb
    LongAlpha = 8,  // #rrggbbaa
};
// The composer: #rgb, #rrggbb and #rrggbbaa, outside code.
inline constexpr int Composer = Short | Long | LongAlpha;
// A message's prose: #rrggbb and #rrggbbaa only (so "#123", an issue, and "#bad" stay words).
inline constexpr int Prose = Long | LongAlpha;
// A message's inline code: every form.
inline constexpr int Code = Short | ShortAlpha | Long | LongAlpha;

struct Hit {
    int start = 0, end = 0; // the "#" and after the last digit
    QString color;          // as #rrggbb or #rrggbbaa, lower case
    bool operator==(const Hit &o) const { return start == o.start && end == o.end && color == o.color; }
};

// The end of a colour of the given forms written at text[i] (its "#"), -1 when there is none.
// The characters around it are read from all of text (from: where the text it may be in starts,
// e.g. an inline code span: what is before it doesn't count; to: where it ends).
int endAt(QStringView text, int i, int forms, int from = 0, int to = -1);
// Every colour of the given forms in text[from, to), in order.
QList<Hit> find(QStringView text, int forms, int from = 0, int to = -1);
// The colours in plain text as typed (the composer, a sent message): code spans on one line
// (`…`, ``…``: a run of backticks to the next run as long) and fenced code (``` or ~~~ lines,
// up to the closing fence, or the end) are found first. composer: the composer's rule (prose
// only, Composer forms); otherwise a message's (Prose forms in prose, Code forms in a code span,
// none in a fence).
QList<Hit> inPlainText(QStringView text, bool composer);
// The fence state after a line (0: not in a fence; else the fence's length * 2, + 1 for ~~~),
// from the state before it: how a highlighter colouring one line at a time knows a fence.
int fenceAfter(QStringView line, int state);
// "#abc" as "#aabbcc", "#abcd" as "#aabbccdd", "#AABBCC" as "#aabbcc" ("" when it isn't a
// colour of one of the four forms).
QString normalized(QStringView hex);
// What the picker's hex field reads: #rgb, #rrggbb (also #rgba, #rrggbbaa), with or without
// the "#", spaces around it ignored: the colour normalized, "" when it isn't one.
QString parse(QStringView typed);
// As CSS writes it: "rgb(255, 136, 0)", or "rgba(255, 136, 0, 0.5)" with an alpha below ff.
QString cssOf(QStringView color);
// A colour as QColor (alpha from the last two digits of #rrggbbaa); invalid when it isn't one.
QColor toColor(QStringView color);
// A message's swatches are images in its text, each after a word joiner (Markdown::render), so
// a selection copied from it would carry U+2060 U+FFFC and the swatch's <img>. From the first
// call on, what the app itself puts on the clipboard (and X11's selection) is cleaned of them:
// the text as written. Called by Markdown when it puts in a swatch; any thread.
void cleanCopies();
// The text without swatches: their U+2060 U+FFFC (and any other U+FFFC, an image's place, which
// means nothing as text), and the joiner a selection ending before its swatch kept.
QString withoutSwatches(QString text);

} // namespace HexColors

// The same for QML, as the singleton HexColors of `import Switchboard` (registerType(): main.cpp,
// and the tests): the picker's field, the tooltips, and the picker's recent colours.
//   HexColors.parse(field.text)  ->  "#ff8800" or ""
class HexColorTools : public QObject {
    Q_OBJECT
public:
    using QObject::QObject;
    static void registerType();
    Q_INVOKABLE QString parse(const QString &typed) const { return HexColors::parse(typed); }
    Q_INVOKABLE QString css(const QString &color) const { return HexColors::cssOf(color); }
    // the recently picked colours list after picking color: it first, once, at most 8
    Q_INVOKABLE QStringList remember(const QStringList &recent, const QString &color) const;
    static QStringList remembered(const QStringList &recent, const QString &color);
};

// "image://swatch/<rrggbb[aa]>/<border [aa]rrggbb>[/gap]": a colour's swatch, a rounded square
// of it (over a checkerboard where it is see-through) with a hairline border in the given colour
// (QML's colour form), so white, black and faint colours stay visible on any theme. With "/gap"
// the image is a quarter wider, the square at its right (the room between a colour and its
// swatch in rich text, where letter spacing doesn't reach). Drawn at the requested size (the
// composer's and the bubbles' swatches), or 48 px high (the rich text of agent messages scales
// it to its <img> size).
class SwatchProvider : public QQuickImageProvider {
public:
    // (loaded off the GUI thread: rich text asks for its images expecting them to come later, and
    // warns for one that is there at once)
    SwatchProvider() : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requestedSize) override;
    static QImage draw(const QString &id, QSize px);
    // the id for a colour, with a border colour (gap: room before the square)
    static QString idFor(const QString &color, const QColor &border, bool gap = false);
    static constexpr qreal GapRatio = 1.25; // a "/gap" swatch's width to its height
};
