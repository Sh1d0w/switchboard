#include "switchboard_tests.h"

// ===== hex colours: the "@color" picker and the swatches (COMP-012) =====

// The rules for which hex colours count, where (switchboard-core: client-contract.md, "Hex
// colours"). The same cases are in the Android app's HexColorsTest: keep them in step.
void SwitchboardTests::hexColorRules() {
    // text, its hits ("start:colour", in order)
    const QList<std::pair<QString, QStringList>> cases = {
        {"#ff8800", {"0:#ff8800"}},
        {"#abc", {}},
        {"#abcd", {}},
        {"#ff8800cc", {"0:#ff8800cc"}},
        {"#1234567", {}},
        {"issue #123 fixed", {}},
        {"a#ff8800", {}},
        {"path/#ff8800", {}},
        {"&#123456;", {}},
        {"##ff8800", {}},
        {"#ff8800x", {}},
        {"#ff8800_", {}},
        {"color: #FF8800;", {"7:#ff8800"}},
        {"see https://x.dev/?c=#aabbcc", {}},
        {"www.x.dev/#aabbcc", {}},
        {"https://x.dev/#aabbcc #ff8800 www.x.dev/#aabbcc\twww.x.dev/#aabbcc\n#00ff00", {"22:#ff8800", "66:#00ff00"}},
        {"`#fff` and #fff", {"1:#ffffff"}},
        {"`#ff8800`", {"1:#ff8800"}},
        {"```\n#ff8800\n```\n#00ff00", {"16:#00ff00"}},
        {"~~~css\n#ff8800", {}},
        {"``a ` #ff8800``", {"6:#ff8800"}},
        {"`unclosed #ff8800", {"10:#ff8800"}},
        {"(#ff8800)", {"1:#ff8800"}},
        {"#ff8800, #00ff00.", {"0:#ff8800", "9:#00ff00"}},
        {"[#ff0000](https://x.dev)", {"1:#ff0000"}},
        {"#ff8800\n#abc", {"0:#ff8800"}},
        {"    ```\n#ff8800", {"8:#ff8800"}},
        {"`#abcd` `#12345`", {"1:#aabbccdd"}},
    };
    auto hits = [](const QString &text) {
        QStringList out;
        for (const auto &h : HexColors::inPlainText(text))
            out << QString::number(h.start) + ":" + h.color;
        return out;
    };
    for (const auto &[text, want] : cases)
        QVERIFY2(hits(text) == want, qPrintable(text + " -> " + hits(text).join(",")));
    // find() and endAt() agree (the URL rule is kept two ways)
    for (const auto &c : cases)
        for (const auto &h : HexColors::find(c.first, HexColors::Code))
            QCOMPARE(HexColors::endAt(c.first, h.start, HexColors::Code), h.end);
    // a long text without a space, full of colours, is read in one pass
    {
        QString run;
        for (int i = 0; i < 40000; ++i)
            run += QStringLiteral(",#ff8800");
        QElapsedTimer t;
        t.start();
        QCOMPARE(HexColors::inPlainText(run).size(), 40000);
        QVERIFY2(t.elapsed() < 1000, qPrintable(QString::number(t.elapsed())));
    }
    // the picker's field: #rgb, #rrggbb (and with alpha), with or without the #
    const QList<std::pair<QString, QString>> typed = {
        {"#ABC", "#aabbcc"}, {"abc", "#aabbcc"}, {"ff8800", "#ff8800"}, {" #ff8800 ", "#ff8800"}, {"#ff88", "#ffff8888"},
        {"#ff8800cc", "#ff8800cc"}, {"##fff", ""}, {"#ggg", ""}, {"", ""}, {"#", ""}, {"#12345", ""}, {"#ff 88 00", ""},
    };
    for (const auto &[in, out] : typed)
        QVERIFY2(HexColors::parse(in) == out, qPrintable(in + " -> " + HexColors::parse(in)));
    QCOMPARE(HexColors::cssOf(u"#ff8800"), QString("rgb(255, 136, 0)"));
    QCOMPARE(HexColors::cssOf(u"#ff880080"), QString("rgba(255, 136, 0, 0.5)"));
    QCOMPARE(HexColors::cssOf(u"#00000000"), QString("rgba(0, 0, 0, 0)"));
    QCOMPARE(HexColors::cssOf(u"#fff"), QString("rgb(255, 255, 255)"));
    // the recent colours: the one picked first, each once, at most 8
    QCOMPARE(HexColorTools::remembered({"#111111", "#222222"}, "#222222"), QStringList({"#222222", "#111111"}));
    QCOMPARE(HexColorTools::remembered({"#1", "#ABC"}, "#ff8800"), QStringList({"#ff8800", "#aabbcc"})); // (only colours, normalized)
    QStringList many;
    for (int i = 0; i < 10; ++i)
        many << QString("#%1%1%1%1%1%1").arg(i);
    QCOMPARE(HexColorTools::remembered(many, "#abcdef").size(), 8);
    // a swatch's picture: the colour inside, the border's at the edge, a checkerboard under a see-through one
    const QImage solid = SwatchProvider::draw(SwatchProvider::idFor("#ff8800", QColor(0, 0, 0)), QSize(28, 28));
    QCOMPARE(solid.pixelColor(14, 14), QColor("#ff8800"));
    QCOMPARE(solid.pixelColor(14, 0).alpha(), 255);
    QCOMPARE(solid.pixelColor(14, 0).red(), 0);
    const QImage clear = SwatchProvider::draw(SwatchProvider::idFor("#00000000", QColor(0, 0, 0)), QSize(28, 28));
    QVERIFY(clear.pixelColor(10, 10) != clear.pixelColor(17, 10)); // (the checks show through)
}

// Agent markdown: a swatch after each colour in prose (#rrggbb, #rrggbbaa) and in inline code
// (every form), none for "#123", in code blocks or in links; a click copies the colour.
void SwitchboardTests::hexColorMarkdown() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    QFile colors(dir.path() + "/theme/colors.toml");
    QVERIFY(colors.open(QIODevice::WriteOnly));
    colors.write(paletteToml("dark"));
    colors.close();
    Theme theme(dir.path());
    Markdown md(&theme);
    auto swatches = [&](const QString &markdown) {
        QTextDocument doc;
        doc.setHtml(md.render(markdown, 15));
        QStringList out;
        for (QTextBlock b = doc.begin(); b.isValid(); b = b.next())
            for (auto it = b.begin(); !it.atEnd(); ++it)
                if (it.fragment().charFormat().isImageFormat()) {
                    const QTextImageFormat f = it.fragment().charFormat().toImageFormat();
                    out << f.name().section('/', 3, 3) + "@" + f.anchorHref();
                }
        return out;
    };
    QCOMPARE(swatches("Brand #FF8800 and `#fff`, issue #123, word #bad, `#123` too"),
             QStringList({"ff8800@color:#ff8800", "ffffff@color:#ffffff", "112233@color:#112233"}));
    QCOMPARE(swatches("```css\na { color: #ff8800; }\n```\n[#00ff00](https://x.dev) https://x.dev/#aabbcc"), QStringList());
    QCOMPARE(swatches("| name | hex |\n|---|---|\n| brand | #ff8800 |"), QStringList({"ff8800@color:#ff8800"})); // (tables too)
    QCOMPARE(swatches("**#ff8800** and _#00ff0080_"), QStringList({"ff8800@color:#ff8800", "00ff0080@color:#00ff0080"}));
    // the swatch follows its colour, joined to it (no line break between them), and the text reads as written
    QTextDocument doc;
    doc.setHtml(md.render("A #ff8800 b", 15));
    QCOMPARE(HexColors::withoutSwatches(doc.toPlainText()), QString("A #ff8800 b"));
    QVERIFY(doc.toRawText().contains(QString("#ff8800") + QChar(QChar::Nbsp) + QChar::ObjectReplacementCharacter));
    // a selection copied from the message gives its text as written: no swatches, nor their spaces
    {
        QQmlEngine engine;
        QQmlComponent c(&engine);
        c.setData("import QtQuick\nTextEdit { width: 600; readOnly: true; selectByMouse: true; textFormat: TextEdit.RichText; wrapMode: TextEdit.Wrap }", QUrl());
        std::unique_ptr<QObject> edit(c.create());
        QVERIFY2(edit, qPrintable(c.errorString()));
        edit->setProperty("text", md.render("Brand #ff8800, code `#fff;` and #00ff0080.", 15));
        QGuiApplication::clipboard()->clear();
        QMetaObject::invokeMethod(edit.get(), "selectAll");
        QMetaObject::invokeMethod(edit.get(), "copy");
        // (cleaned once the copy is through: the clipboard's change is queued)
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("Brand #ff8800, code #fff; and #00ff0080."));
        const QMimeData *copied = QGuiApplication::clipboard()->mimeData();
        QVERIFY(copied && copied->hasHtml() && !copied->html().contains("image://swatch") && copied->html().contains("#ff8800"));
        for (const QString &f : copied->formats()) // (every form of it: the text under another name, a document)
            QVERIFY2(!QString::fromUtf8(copied->data(f)).contains(QChar::ObjectReplacementCharacter) && !copied->data(f).contains("image://swatch"), qPrintable(f));
        QVERIFY(!copied->formats().contains("application/vnd.oasis.opendocument.text"));
        QVERIFY(!copied->html().contains("&nbsp;") && !copied->html().contains(QChar(QChar::Nbsp)) && !copied->html().contains(QChar(0x2060)));
        // a selection from the middle of one colour to the middle of the next: the same
        const QString all = edit->property("text").toString();
        QTextDocument shown;
        shown.setHtml(all);
        const int from = int(shown.toRawText().indexOf("8800")), to = int(shown.toRawText().indexOf("#fff")) + 2;
        QMetaObject::invokeMethod(edit.get(), "select", Q_ARG(int, from), Q_ARG(int, to));
        QMetaObject::invokeMethod(edit.get(), "copy");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("8800, code #f"));
        // one that ends in the room before a swatch has none of it
        QMetaObject::invokeMethod(edit.get(), "select", Q_ARG(int, 2), Q_ARG(int, int(shown.toRawText().indexOf(QChar(QChar::Nbsp))) + 1));
        QMetaObject::invokeMethod(edit.get(), "copy");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("and #ff8800"));
        QVERIFY(!QGuiApplication::clipboard()->mimeData()->html().contains("&nbsp;") && !QGuiApplication::clipboard()->mimeData()->html().contains(QChar(QChar::Nbsp)));
        for (const QString &f : QGuiApplication::clipboard()->mimeData()->formats())
            if (f.startsWith("text/plain"))
                QCOMPARE(QString::fromUtf8(QGuiApplication::clipboard()->mimeData()->data(f)), QString("and #ff8800"));
        // (a space the message has itself, after a colour or not, is copied)
        QMetaObject::invokeMethod(edit.get(), "select", Q_ARG(int, 0), Q_ARG(int, 6));
        QMetaObject::invokeMethod(edit.get(), "copy");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("Brand "));
        edit->setProperty("text", md.render("x #ff880g y and [#00ff00 z](https://example.com)", 15));
        QMetaObject::invokeMethod(edit.get(), "select", Q_ARG(int, 0), Q_ARG(int, 10));
        QMetaObject::invokeMethod(edit.get(), "copy");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("x #ff880g "));
        // a no-break space the message has itself stays: after a colour (it comes after the
        // swatch), and in a copy without colours, which is left as it was (its formats too) and
        // the clipboard is not written again
        {
            const QString nb(QChar(QChar::Nbsp));
            edit->setProperty("text", md.render("x #ff8800" + nb + "next", 15));
            shown.setHtml(edit->property("text").toString());
            QVERIFY(shown.toRawText().contains(QString("#ff8800") + nb + QChar::ObjectReplacementCharacter + nb + "next"));
            QMetaObject::invokeMethod(edit.get(), "select", Q_ARG(int, 0), Q_ARG(int, int(shown.toRawText().indexOf("next"))));
            QMetaObject::invokeMethod(edit.get(), "copy");
            QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("x #ff8800 "));
            QSignalSpy changes(QGuiApplication::clipboard(), &QClipboard::changed);
            edit->setProperty("text", md.render("10" + nb + "km wide and 5" + nb, 15));
            QMetaObject::invokeMethod(edit.get(), "selectAll");
            QMetaObject::invokeMethod(edit.get(), "copy");
            QTest::qWait(150);
            QCOMPARE(changes.count(), 1); // (the copy itself)
            QCOMPARE(QGuiApplication::clipboard()->text(), QString("10 km wide and 5 "));
            QVERIFY(QGuiApplication::clipboard()->mimeData()->html().contains("&nbsp;") || QGuiApplication::clipboard()->mimeData()->html().contains(nb));
            // one with a colour and a no-break space elsewhere: cleaned once, the space kept
            changes.clear();
            edit->setProperty("text", md.render("10" + nb + "km of #ff8800 paint", 15));
            QMetaObject::invokeMethod(edit.get(), "selectAll");
            QMetaObject::invokeMethod(edit.get(), "copy");
            QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("10 km of #ff8800 paint"));
            QTest::qWait(150);
            QCOMPARE(changes.count(), 2); // (the copy and its cleaning)
            QVERIFY(QGuiApplication::clipboard()->mimeData()->html().contains("&nbsp;") || QGuiApplication::clipboard()->mimeData()->html().contains(nb));
        }
        // a heading's swatch is its text's size, a paragraph's the body's
        {
            static const QRegularExpression width("<img[^>]*src=\"image://swatch/[^>]*width=\"(\\d+)\"");
            const int body = width.match(md.render("A #ff8800 b", 15)).captured(1).toInt();
            const int h1 = width.match(md.render("# A #ff8800 b", 15)).captured(1).toInt(), h3 = width.match(md.render("### A #ff8800 b", 15)).captured(1).toInt();
            QCOMPARE(body, 12);
            QCOMPARE(h1, 18); // (0.8 of 22 px)
            QCOMPARE(h3, 14);
            QCOMPARE(width.match(md.render("`#fff`", 15)).captured(1).toInt(), body);
        }
        // a swatch leaves its line's height alone: a paragraph is as tall with colours as without
        // (in prose, bold, a heading and code; "#ff880g" isn't one)
        auto height = [&](const QString &markdown) {
            edit->setProperty("text", md.render(markdown, 15));
            return edit->property("contentHeight").toReal();
        };
        for (const QString text : {"one #ff8800 two\\\nthree\\\nfour #00ff0080 five", "**#ff8800** and `#fff` here", "## Heading #ff8800"}) {
            const qreal with = height(text);
            QVERIFY(edit->property("text").toString().contains("image://swatch/"));
            const qreal without = height(QString(text).replace("#ff8800", "#ff880g").replace("#00ff0080", "#00ff008g").replace("#fff", "#ffg"));
            QVERIFY(!edit->property("text").toString().contains("image://swatch/"));
            QVERIFY2(qAbs(with - without) < 0.5, qPrintable(QString("%1: %2 vs %3").arg(text).arg(with).arg(without)));
        }
    }
    // a click on one copies the colour, and says so
    Backend b("http://127.0.0.1:1");
    QSignalSpy toast(&b, &Backend::toast);
    QVERIFY(b.openLink("color:#ff8800"));
    QCOMPARE(QGuiApplication::clipboard()->text(), QString("#ff8800"));
    QCOMPARE(toast.last().first().toString(), QString("Copied #ff8800"));
    QVERIFY(!b.openLink("color:#nothex"));
}

// The composer: "@color" opens the colour picker (Color first in the @ list), which puts the
// colour in as its hex; each hex colour in the text gets a swatch after it, which opens the
// picker again to change that colour in place. Esc leaves the text as typed.
void SwitchboardTests::hexColorComposer() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "POST" && req.path == "/threads/t1/messages") {
            body = "{}";
            return true;
        }
        return false;
    };
    for (const QString look : {"dark", "light"}) {
        TempPrefs prefs; // (the recent colours)
        AppHarness h(host.url(), look);
        stubMentionModels(h.backend);
        h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"title", "Palette"},
                                                    {"model_id", "pv_w/claude-opus-5-5"}});
        h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
        h.backend.m_projectId = "p";
        h.backend.m_threadId = "t1";
        QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
        QObject *pane = h.find("pane");
        emit h.backend.threadSelected();
        emit h.backend.threadChanged();
        QObject *input = pane->property("composer").value<QObject *>();
        QObject *picker = pane->property("colorPicker").value<QObject *>();
        QObject *tokens = pane->property("mentions").value<QObject *>();
        QVERIFY(input && picker && tokens);
        QMetaObject::invokeMethod(input, "forceActiveFocus");
        auto text = [&] { return input->property("text").toString(); };
        auto list = [&] { return h.find("mentionList"); };
        auto field = [&] { return h.find("colorHex"); };
        auto swatches = [&] {
            QStringList out;
            for (const auto &v : tokens->property("swatchList").toList())
                out << v.toMap().value("start").toString() + ":" + v.toMap().value("color").toString();
            return out;
        };

        // "@c", "@co": Color first, the first model highlighted (Enter there still takes a
        // model: claude…, codestral…); from "@col" on Color is, and Enter opens the picker,
        // leaving the text as typed
        h.type("the brand is @c");
        QTRY_VERIFY(pane->property("mentionListOpen").toBool());
        QCOMPARE(h.eval(pane, "mentionPicker.rows[0].kind").toString(), QString("color"));
        QVERIFY(h.eval(pane, "mentionPicker.modelRows.some(r => r.usable)").toBool());
        QTRY_COMPARE(list()->property("currentIndex").toInt(), 1);
        h.type("o");
        QCOMPARE(h.eval(pane, "mentionPicker.rows[0].kind").toString(), QString("color"));
        if (h.eval(pane, "mentionPicker.modelRows.some(r => r.usable)").toBool())
            QTRY_COMPARE(list()->property("currentIndex").toInt(), 1);
        h.type("l");
        QCOMPARE(h.eval(pane, "mentionPicker.rows[0].kind").toString(), QString("color"));
        QTRY_COMPARE(list()->property("currentIndex").toInt(), 0);
        if (look == "dark")
            h.shot("color-mention-row");
        h.key(Qt::Key_Return);
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(text(), QString("the brand is @col"));
        QVERIFY(!pane->property("mentionListOpen").toBool());
        QTRY_VERIFY(field()->property("activeFocus").toBool());
        // a colour typed in (any case, without the #), Enter: it replaces "@col", with a space after
        field()->setProperty("text", "");
        h.type("F80");
        QCOMPARE(h.eval(picker, "value").toString(), QString("#ff8800"));
        h.shot("color-picker-" + look);
        h.key(Qt::Key_Return);
        QTRY_VERIFY(!picker->property("opened").toBool());
        QCOMPARE(text(), QString("the brand is #ff8800 "));
        QCOMPARE(input->property("cursorPosition").toInt(), int(text().size()));
        QTRY_COMPARE(swatches(), QStringList({"13:#ff8800"}));
        QCOMPARE(h.backend.pref("colorPicker/recent").toStringList(), QStringList({"#ff8800"}));

        // "@color", Esc: as typed, and the @ list stays shut for it
        h.type("on @color");
        QTRY_VERIFY(pane->property("mentionListOpen").toBool());
        h.key(Qt::Key_Return);
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(h.eval(picker, "value").toString(), QString("#ff8800")); // (the last one picked)
        // by keys: Shift+Tab from the hex to the hue bar and the square, Tab back and on to the
        // button; the arrows move the colour by a step, with Shift by a larger one; each shows its ring
        {
            auto focused = [&](const char *name) { return h.find(name)->property("activeFocus").toBool(); };
            auto ring = [&](const char *name) { return h.find(name)->findChild<QObject *>("focusRing")->property("visible").toBool(); };
            auto num = [&](const char *prop) { return picker->property(prop).toReal(); };
            QTRY_VERIFY(focused("colorHex"));
            QVERIFY(!ring("colorSquare") && !ring("hueBar") && !ring("colorInsert"));
            h.key(Qt::Key_Backtab, Qt::ShiftModifier);
            QTRY_VERIFY(focused("hueBar"));
            QVERIFY(ring("hueBar"));
            const qreal hue = num("hue");
            h.key(Qt::Key_Right);
            QVERIFY(qAbs(num("hue") - (hue + 0.01)) < 1e-6);
            h.key(Qt::Key_Right, Qt::ShiftModifier);
            QVERIFY(qAbs(num("hue") - (hue + 0.11)) < 1e-6);
            for (int i = 0; i < 12; ++i)
                h.key(Qt::Key_Left, Qt::ShiftModifier);
            QCOMPARE(num("hue"), 0.0); // (it stops at the bar's ends)
            h.key(Qt::Key_Backtab, Qt::ShiftModifier);
            QTRY_VERIFY(focused("colorSquare"));
            QVERIFY(ring("colorSquare") && !ring("hueBar"));
            QCOMPARE(num("sat"), 1.0);
            QCOMPARE(num("val"), 1.0);
            h.key(Qt::Key_Left);
            h.key(Qt::Key_Down, Qt::ShiftModifier);
            QVERIFY(qAbs(num("sat") - 0.99) < 1e-6 && qAbs(num("val") - 0.9) < 1e-6);
            h.key(Qt::Key_Right, Qt::ShiftModifier);
            h.key(Qt::Key_Up);
            QVERIFY(qAbs(num("sat") - 1) < 1e-6 && qAbs(num("val") - 0.91) < 1e-6);
            // (the hex follows, and the text behind is as it was)
            QCOMPARE(field()->property("text").toString(), h.eval(picker, "value").toString());
            QCOMPARE(field()->property("text").toString(), QString("#e80000"));
            QCOMPARE(text(), QString("the brand is #ff8800 on @color"));
            if (look == "dark")
                h.shot("color-picker-keys");
            h.key(Qt::Key_Tab);
            QTRY_VERIFY(focused("hueBar"));
            h.key(Qt::Key_Tab);
            QTRY_VERIFY(focused("colorHex"));
            h.key(Qt::Key_Tab);
            QTRY_VERIFY(focused("colorInsert"));
            QVERIFY(ring("colorInsert"));
            h.key(Qt::Key_Backtab, Qt::ShiftModifier);
            QTRY_VERIFY(focused("colorHex"));
        }
        pressEscapeOnPopup(&h.view, picker);
        QTRY_VERIFY(!picker->property("opened").toBool());
        QCOMPARE(text(), QString("the brand is #ff8800 on @color"));
        QTRY_VERIFY(input->property("activeFocus").toBool());
        QVERIFY(!pane->property("mentionListOpen").toBool());

        // typed by hand, a light and a dark one, as a sent message shows them: "#123" and "#fff"
        // are words in prose, code takes the short form too
        input->setProperty("text", "");
        h.type("#123 #fff #ffffff, ink #1a1b26 and `#0f0`");
        QTRY_COMPARE(swatches(), QStringList({"10:#ffffff", "23:#1a1b26", "36:#00ff00"}));
        // a copy from the field is the text as typed
        QGuiApplication::clipboard()->clear();
        QMetaObject::invokeMethod(input, "selectAll");
        QMetaObject::invokeMethod(input, "copy");
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), text());
        QMetaObject::invokeMethod(input, "deselect");
        input->setProperty("cursorPosition", int(text().size()));
        QQuickItem *ink = nullptr;
        QTRY_VERIFY((ink = [&]() -> QQuickItem * {
            const auto items = itemsNamed(h.view.contentItem(), "composerSwatch");
            return items.size() == 3 ? items[1] : nullptr;
        }()));
        // (in the room after the last digit: right of it, on its line, not over the next character)
        auto *in = qobject_cast<QQuickItem *>(input);
        QRectF last, next;
        QMetaObject::invokeMethod(in, "positionToRectangle", Q_RETURN_ARG(QRectF, last), Q_ARG(int, 29));
        QMetaObject::invokeMethod(in, "positionToRectangle", Q_RETURN_ARG(QRectF, next), Q_ARG(int, 30));
        const QRectF sw = ink->mapRectToItem(in, QRectF(0, 0, ink->width(), ink->height()));
        QVERIFY2(sw.left() > last.x() && sw.right() < next.x(), qPrintable(QString("%1-%2 vs %3..%4").arg(sw.left()).arg(sw.right()).arg(last.x()).arg(next.x())));
        QVERIFY(sw.top() >= last.y() - 1 && sw.bottom() <= last.y() + last.height() + 1);
        h.shot("color-composer-swatches-" + look);
        // a click on a swatch: the picker on that colour; picking changes it in place (no space added)
        h.click(ink);
        QTRY_VERIFY(picker->property("opened").toBool());
        QCOMPARE(h.eval(picker, "value").toString(), QString("#1a1b26"));
        QCOMPARE(picker->property("action").toString(), QString("Change"));
        field()->setProperty("text", "#2b2d3a");
        QTRY_VERIFY(field()->property("activeFocus").toBool());
        h.key(Qt::Key_Return);
        QTRY_VERIFY(!picker->property("opened").toBool());
        QCOMPARE(text(), QString("#123 #fff #ffffff, ink #2b2d3a and `#0f0`"));
        // the picker gives the colour its square and bar show, for every colour (hue 1 is red again)
        for (const QString c : {"#000000", "#ffffff", "#ff0000", "#00ff00", "#0000ff", "#7aa2f7", "#808080", "#123456", "#fedcba", "#ff00ff", "#010203"}) {
            QMetaObject::invokeMethod(picker, "setColor", Q_ARG(QVariant, c));
            QCOMPARE(h.eval(picker, "value").toString(), c);
        }
        picker->setProperty("hue", 1.0);
        picker->setProperty("sat", 1.0);
        picker->setProperty("val", 1.0);
        QCOMPARE(h.eval(picker, "value").toString(), QString("#ff0000"));
        QMetaObject::invokeMethod(picker, "setColor", Q_ARG(QVariant, QString("#11223380"))); // (a see-through one keeps its alpha)
        QCOMPARE(h.eval(picker, "value").toString(), QString("#11223380"));
        // another chat: the picker open for this one's message closes
        QMetaObject::invokeMethod(pane, "pickColor", Q_ARG(QVariant, QString("#2b2d3a")), Q_ARG(QVariant, 18), Q_ARG(QVariant, 25), Q_ARG(QVariant, false));
        QTRY_VERIFY(picker->property("opened").toBool());
        emit h.backend.threadSelected();
        QTRY_VERIFY(!picker->property("opened").toBool());
        QCOMPARE(text(), QString("#123 #fff #ffffff, ink #2b2d3a and `#0f0`"));
        // the recent colours, newest first, each once; a click on one picks it
        QCOMPARE(h.backend.pref("colorPicker/recent").toStringList(), QStringList({"#2b2d3a", "#ff8800"}));
        // a long text wraps: each swatch stays with its colour
        input->setProperty("text", "");
        h.type("one two three four five six seven eight nine ten eleven twelve thirteen fourteen fifteen sixteen #00ff00 seventeen #ff00ff eighteen");
        QTRY_COMPARE(swatches().size(), 2);
        for (QQuickItem *s : itemsNamed(h.view.contentItem(), "composerSwatch"))
            QVERIFY(s->x() > 0 && s->x() + s->width() < in->width() + 1);
        h.shot("color-composer-wrap-" + look);
        // sent as typed: the hex is just text
        input->setProperty("text", "");
        h.type("use #ff8800");
        const int sent = host.count("POST", "/threads/t1/messages");
        h.key(Qt::Key_Return);
        QTRY_COMPARE(host.count("POST", "/threads/t1/messages"), sent + 1);
        QCOMPARE(host.log.last().body["text"].toString(), QString("use #ff8800"));
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// A sent message's colours (its prose's #rrggbb, its code spans' every form) get swatches; a
// click copies one. An agent's answer gets them from the markdown (hexColorMarkdown).
void SwitchboardTests::hexColorTranscript() {
    for (const QString look : {"dark", "light"}) {
        AppHarness h("http://127.0.0.1:1", look, 760, 360);
        h.backend.m_chat.apply(ev(1, "user_message", {{"text", "Make the header #1a1b26 with `#fff` text, like issue #123"}}));
        h.backend.m_chat.apply(ev(2, "assistant_text", {{"message_id", "m1"}, {"text", "Done: the header is now **#1a1b26** and its text `#fff`.\n\nIssue #123 stays a number; a translucent overlay is #00000080."}}));
        QVERIFY2(h.load("Rectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.topMargin: 20; model: backend.chat; delegate: MessageDelegate { columnWidth: 720 } } }"),
                 qPrintable(h.warnings.join("\n")));
        QQuickItem *bubble = nullptr;
        QTRY_VERIFY((bubble = h.showing("userText")));
        QObject *styled = bubble->parentItem()->findChild<QObject *>("userMentions");
        QStringList colours;
        for (const auto &v : styled->property("swatchList").toList())
            colours << v.toMap().value("color").toString();
        QCOMPARE(colours, QStringList({"#1a1b26", "#ffffff"}));
        QTRY_COMPARE(itemsNamed(h.view.contentItem(), "messageSwatch").size(), 2);
        h.shot("color-transcript-" + look);
        // a click on the bubble's swatch copies its colour
        QGuiApplication::clipboard()->clear();
        h.click(itemsNamed(h.view.contentItem(), "messageSwatch")[0]);
        QTRY_COMPARE(QGuiApplication::clipboard()->text(), QString("#1a1b26"));
        QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
    }
}

// The colour picker and the calendar are open over the page: a click in them is theirs alone.
void SwitchboardTests::pickersKeepTheirClicks() {
    QmlHarness h(500, 640);
    h.view.engine()->addImageProvider("swatch", new SwatchProvider);
    h.backend.setPref("colorPicker/recent", QStringList{"#2b2d3a", "#ff8800"});
    QVERIFY(h.load("import QtQuick\nimport Switchboard\nItem { width: 500; height: 640;"
                   " Item { objectName: \"under\"; property int taps: 0; anchors.fill: parent; TapHandler { onTapped: parent.taps++ } }"
                   " ColorPicker { x: 20; y: 20 }"
                   " CalendarPopup { objectName: \"calendar\"; x: 20; y: 20; year: 2026; month: 6; day: 10; allowPast: true } }"));
    QObject *under = h.find("under"), *colors = h.find("colorPicker"), *calendar = h.find("calendar");

    QMetaObject::invokeMethod(colors, "openWith", Q_ARG(QVariant, QString("#2b2d3a")));
    QTRY_VERIFY(colors->property("opened").toBool());
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "recentColor").size(), 2);
    QQuickItem *orange = itemsNamed(h.view.contentItem(), "recentColor").value(1);
    h.click(orange);
    QTRY_COMPARE(colors->property("value").toString(), QString("#ff8800"));
    QCOMPARE(under->property("taps").toInt(), 0);
    QSignalSpy picked(colors, SIGNAL(picked(QString)));
    QTest::mouseDClick(&h.view, Qt::LeftButton, {}, orange->mapToScene(QPointF(12, 12)).toPoint());
    QTRY_COMPARE(picked.size(), 1);
    QCOMPARE(picked[0][0].toString(), QString("#ff8800"));
    QCOMPARE(under->property("taps").toInt(), 0);
    QTRY_VERIFY(!colors->property("visible").toBool());

    QMetaObject::invokeMethod(calendar, "open");
    QTRY_VERIFY(calendar->property("opened").toBool());
    QSignalSpy day(calendar, SIGNAL(picked(int,int,int)));
    h.click(itemsNamed(h.view.contentItem(), "calendarDay").value(17));
    QTRY_COMPARE(day.size(), 1);
    QCOMPARE(under->property("taps").toInt(), 0);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}
