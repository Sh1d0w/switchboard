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
