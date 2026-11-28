#include "markdown.h"

#include <QColor>
#include <QFont>
#include <QFontDatabase>
#include <QRegularExpression>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>

#include "theme.h"

static bool isCodeBlock(const QTextBlock &b) {
    const QTextBlockFormat f = b.blockFormat();
    return f.hasProperty(QTextFormat::BlockCodeFence) || f.hasProperty(QTextFormat::BlockCodeLanguage);
}

QString Markdown::render(const QString &markdown, int px) const {
    // Agent-written markdown may embed images from anywhere: show them as links instead.
    static const QRegularExpression image(R"(!\[([^\]]*)\]\(([^)]*)\))");
    QString md = markdown;
    md.replace(image, QStringLiteral("[▣ \\1](\\2)"));

    QTextDocument doc;
    QFont base;
    base.setPixelSize(px);
    doc.setDefaultFont(base);
    doc.setMarkdown(md, QTextDocument::MarkdownDialectGitHub);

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
            if (code) {
                cf.setFont(mono);
                cf.setForeground(strong);
            } else if (heading > 0) {
                cf.setFontPointSize(-1);
                QFont h = base;
                h.setPixelSize(heading == 1 ? px + 7 : heading == 2 ? px + 4 : px + 2);
                h.setWeight(QFont::DemiBold);
                cf.setFont(h);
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
            } else if (cf.fontItalic()) {
                cf.setForeground(text);
            } else {
                cf.setForeground(text);
            }
            cur.setPosition(frag.position());
            cur.setPosition(frag.position() + frag.length(), QTextCursor::KeepAnchor);
            cur.setCharFormat(cf);
        }
    }
    return doc.toHtml();
}
