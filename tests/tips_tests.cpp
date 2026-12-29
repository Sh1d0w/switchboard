#include "switchboard_tests.h"

// ---- the tooltips (src/tip.h) ----
// One popup shows every Tip: its box where it lies in the window, for the checks below.
QObject *SwitchboardTests::tipPopup(QmlHarness &h) {
    const auto all = h.view.engine()->findChildren<QObject *>("tip");
    return all.size() == 1 ? all.first() : nullptr;
}

QRectF SwitchboardTests::tipRect(QObject *tip) {
    auto *bg = qvariant_cast<QQuickItem *>(tip->property("background"));
    return bg ? QRectF(bg->mapToScene(QPointF(0, 0)), bg->size()) : QRectF();
}

QString SwitchboardTests::tipSays(QmlHarness &h) { // "" when none is open
    QObject *tip = tipPopup(h);
    return tip && tip->property("opened").toBool() ? tip->property("text").toString() : QString();
}

QPoint SwitchboardTests::middleOf(QObject *o) {
    auto *i = qobject_cast<QQuickItem *>(o);
    return i->mapToScene(QPointF(i->width() / 2, i->height() / 2)).toPoint();
}

// Its colours come from the theme, and its text reads on them in any palette (4.5:1).
void SwitchboardTests::tipFollowsTheTheme() {
    auto channel = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    auto lum = [&](const QColor &c) { return 0.2126 * channel(c.redF()) + 0.7152 * channel(c.greenF()) + 0.0722 * channel(c.blueF()); };
    for (const QString &look : {QStringLiteral("dark"), QStringLiteral("light")}) {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        QVERIFY(colors.open(QIODevice::WriteOnly));
        colors.write(paletteToml(look));
        colors.close();
        Theme theme(dir.path());
        QmlHarness h(400, 200);
        h.view.rootContext()->setContextProperty("theme", &theme);
        QVERIFY2(h.load("import QtQuick\nimport Switchboard\nimport \"qrc:/\"\nItem { Item { x: 200; y: 100; width: 20; height: 20; Tip.shown: true; Tip.text: \"Mute\"; Tip.keys: \"M\" } }"),
                 qPrintable(h.warnings.join("\n")));
        QTRY_COMPARE(tipSays(h), QString("Mute"));
        QObject *tip = tipPopup(h);
        const QColor ground = tip->findChild<QObject *>("tipBox")->property("color").value<QColor>();
        const QColor ink = tip->findChild<QObject *>("tipText")->property("color").value<QColor>();
        const double hi = std::max(lum(ink), lum(ground)), lo = std::min(lum(ink), lum(ground));
        QVERIFY2((hi + 0.05) / (lo + 0.05) >= 4.5, qPrintable(ink.name() + " on " + ground.name()));
        QCOMPARE(lum(ground) > 0.5, look == "light");
        QCOMPARE(tip->findChild<QObject *>("tipText")->property("textFormat").toInt(), int(Qt::PlainText)); // (a title's "<" shows as typed)
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
}

// Wrapped text stops at four lines; a long first line never costs the lines written after it.
void SwitchboardTests::tipKeepsItsWrittenLines() {
    QmlHarness h(600, 300);
    const QString longName = QStringLiteral("a-very-long-model-name-with-its-date-and-variant ").repeated(2).trimmed();
    QVERIFY2(h.load(("import QtQuick\nimport Switchboard\nItem { Item { objectName: \"at\"; x: 300; y: 200; width: 20; height: 20; Tip.shown: true; Tip.text: \"" + longName + "\\nInput 1\\nCache 2\\n$6.42\" } }").toUtf8()),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(!tipSays(h).isEmpty());
    QObject *line = tipPopup(h)->findChild<QObject *>("tipText");
    QVERIFY(line->property("lineCount").toInt() > 4);
    QVERIFY(!line->property("truncated").toBool());
    auto *tip = qobject_cast<Tip *>(qmlAttachedPropertiesObject<Tip>(h.find("at"), false));
    tip->setText(longName.repeated(8));
    QTRY_VERIFY(line->property("truncated").toBool());
    QCOMPARE(line->property("lineCount").toInt(), 4);
}

// 6 px above its item and centred on it, below it without room above, 8 px from the window's
// edge; as wide as its text up to 280 px, the second time as the first.
void SwitchboardTests::tipSitsOverItsItem() {
    QmlHarness h(1000, 500);
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nItem {"
                    " Item { objectName: \"mid\"; x: 500; y: 300; width: 100; height: 28; property bool on: false; property string says: \"\"; Tip.shown: on; Tip.text: says }"
                    " Item { objectName: \"corner\"; x: 960; y: 4; width: 28; height: 28; property bool on: false; property string says: \"\"; Tip.shown: on; Tip.text: says } }"),
             qPrintable(h.warnings.join("\n")));
    const QString longText = QString("Fix the empty cart after signing in on the checkout page ").repeated(12).trimmed();
    for (const char *name : {"mid", "corner"})
        for (const QString &text : {QStringLiteral("Mute"), longText, longText, QStringLiteral("Mute")}) {
            auto *item = qobject_cast<QQuickItem *>(h.find(name));
            item->setProperty("says", text);
            item->setProperty("on", true);
            QTRY_COMPARE(tipSays(h), text);
            QObject *tip = tipPopup(h);
            const QRectF at(item->mapToScene(QPointF(0, 0)), item->size());
            QTRY_COMPARE(tip->property("parent").value<QQuickItem *>(), item);
            const QRectF box = tipRect(tip);
            const QString where = QString("%1: %2,%3 %4x%5").arg(name).arg(box.x()).arg(box.y()).arg(box.width()).arg(box.height());
            QVERIFY2(box.width() <= 280, qPrintable(where));
            QVERIFY2(text == longText ? box.width() > 200 && box.height() == 4 * 16 + 10 : box.width() < 60 && box.height() == 26, qPrintable(where));
            if (item->y() > 100) {
                QVERIFY2(std::abs(box.center().x() - at.center().x()) <= 1, qPrintable(where));
                QCOMPARE(box.bottom(), at.top() - 6);
            } else {
                QVERIFY2(box.right() <= 992 && box.top() == at.bottom() + 6, qPrintable(where));
            }
            item->setProperty("on", false);
            QTRY_COMPARE(tipSays(h), QString());
        }
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// One at a time: on a chip in a card the chip's, back on the card the card's. The pointer on
// the tooltip itself keeps it; a click closes it until the pointer comes again.
void SwitchboardTests::oneTipAtATime() {
    QmlHarness h(600, 300);
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nimport \"qrc:/\"\nItem { Rectangle { objectName: \"card\"; x: 100; y: 150; width: 400; height: 40; property bool busy: false;"
                    " HoverHandler { id: ch } Tip.shown: ch.hovered && !busy; Tip.text: \"The card\";"
                    " Chip { objectName: \"chip\"; x: 300; y: 10; text: \"allowed\"; tip: \"The chip\" } } }"),
             qPrintable(h.warnings.join("\n")));
    auto *card = qobject_cast<QQuickItem *>(h.find("card"));
    const QPoint chip = middleOf(h.find("chip")), onCard = card->mapToScene(QPointF(40, 20)).toPoint(), away(20, 20);
    QTest::mouseMove(&h.view, away);
    QTest::mouseMove(&h.view, onCard);
    QTRY_COMPARE(tipSays(h), QString("The card"));
    QTest::mouseMove(&h.view, chip);
    QTRY_COMPARE(tipSays(h), QString("The chip"));
    QCOMPARE(h.view.engine()->findChildren<QObject *>("tip").size(), 1);
    QTest::mouseMove(&h.view, onCard);
    QTRY_COMPARE(tipSays(h), QString("The card"));
    QTest::mouseMove(&h.view, tipRect(tipPopup(h)).center().toPoint());
    QTest::qWait(400); // (longer than it stays without the pointer)
    QCOMPARE(tipSays(h), QString("The card"));
    QTest::mouseMove(&h.view, away);
    QTRY_COMPARE(tipSays(h), QString());
    QTest::mouseMove(&h.view, onCard);
    QTRY_COMPARE(tipSays(h), QString("The card"));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, onCard);
    QTRY_COMPARE(tipSays(h), QString());
    QTest::mouseMove(&h.view, onCard + QPoint(4, 0));
    QTest::qWait(700); // (longer than it takes to open)
    QCOMPARE(tipSays(h), QString());
    // (nor once the click's own work is done)
    card->setProperty("busy", true);
    card->setProperty("busy", false);
    QTest::qWait(700);
    QCOMPARE(tipSays(h), QString());
    QTest::mouseMove(&h.view, away);
    QTest::mouseMove(&h.view, onCard);
    QTRY_COMPARE(tipSays(h), QString("The card"));
    // (the pointer left while it worked: it shows again)
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, onCard);
    card->setProperty("busy", true);
    QTest::mouseMove(&h.view, away);
    card->setProperty("busy", false);
    QTest::mouseMove(&h.view, onCard);
    QTRY_COMPARE(tipSays(h), QString("The card"));
    // it goes with its item, the pointer on it or not
    QTest::mouseMove(&h.view, tipRect(tipPopup(h)).center().toPoint());
    card->setVisible(false);
    QTRY_COMPARE(tipSays(h), QString());
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// In a column of icons it opens to the right of its item, over none of the others; the next one goes above again.
void SwitchboardTests::tipBesideItsItem() {
    QmlHarness h(400, 200);
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nItem {"
                    " Item { objectName: \"icon\"; x: 20; y: 80; width: 36; height: 30; HoverHandler { id: a } Tip.shown: a.hovered; Tip.text: \"Machines\"; Tip.beside: true }"
                    " Item { objectName: \"plain\"; x: 200; y: 80; width: 36; height: 30; HoverHandler { id: b } Tip.shown: b.hovered; Tip.text: \"Other\" } }"),
             qPrintable(h.warnings.join("\n")));
    QTest::mouseMove(&h.view, middleOf(h.find("icon")));
    QTRY_COMPARE(tipSays(h), QString("Machines"));
    const QRectF box = tipRect(tipPopup(h));
    QCOMPARE(box.left(), 20.0 + 36 + 6);
    QVERIFY(qAbs(box.center().y() - 95) <= 1);
    QTest::mouseMove(&h.view, middleOf(h.find("plain")));
    QTRY_COMPARE(tipSays(h), QString("Other"));
    QVERIFY(tipRect(tipPopup(h)).bottom() <= 80);
}

// Tab shows a control's tooltip and Esc closes it; a help note opens the same way, below its
// icon, and Enter opens its page of the docs. A disabled button says why.
void SwitchboardTests::tipByKeyboard() {
    QmlHarness h(600, 300);
    QVERIFY2(h.load("import QtQuick\nimport Switchboard\nimport \"qrc:/\"\nItem { property int escapes: 0; Shortcut { sequence: \"Esc\"; onActivated: escapes++ } Row { x: 200; y: 150; spacing: 20;"
                    " IconButton { objectName: \"gear\"; icon: \"settings\"; tip: \"Settings\"; keys: \"Ctrl+,\"; activeFocusOnTab: true }"
                    " InfoTip { objectName: \"help\"; text: \"What it does.\"; doc: \"concepts/skills.md\" }"
                    " PrimaryButton { objectName: \"off\"; text: \"Remove\"; enabled: false; Tip.shown: pointed; Tip.text: \"Stop it first.\" } }"
                    " Column { x: 20; y: 190; spacing: 4;"
                    " CopyButton { objectName: \"copy\"; text: \"x\"; word: \"Copy the address\" }"
                    " Row { PrimaryButton { objectName: \"on\"; text: \"Run\"; Tip.shown: pointed; Tip.text: \"Runs it now\" }"
                    " ConfirmButton { objectName: \"sure\"; text: \"Delete\"; Tip.shown: pointed; Tip.text: \"It can't come back\" } }"
                    " SettingsListRow { objectName: \"row\"; width: 150; title: \"Name\"; subtitle: \"A long subtitle that is cut off\"; compact: true; clickable: true } } }"),
             qPrintable(h.warnings.join("\n")));
    QTest::keyClick(&h.view, Qt::Key_Tab);
    QTRY_COMPARE(tipSays(h), QString("Settings"));
    QCOMPARE(tipPopup(h)->property("keys").toString(), QString("Ctrl+,"));
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QTRY_COMPARE(tipSays(h), QString());
    QTest::keyClick(&h.view, Qt::Key_Tab);
    QTRY_COMPARE(tipSays(h), QString("What it does."));
    QObject *tip = tipPopup(h);
    QCOMPARE(tipRect(tip).width(), 300.0);
    auto *help = qobject_cast<QQuickItem *>(h.find("help"));
    QCOMPARE(tipRect(tip).top(), help->mapToScene(QPointF(0, help->height())).y() + 6);
    m_opened.clear();
    QTest::keyClick(&h.view, Qt::Key_Return);
    QTRY_COMPARE(m_opened.size(), 1);
    QVERIFY(m_opened.first().toString().endsWith("/docs/site/concepts/skills.md"));
    // its link takes a click
    auto *link = tip->findChild<QQuickItem *>("tipLink");
    QTest::mouseMove(&h.view, middleOf(help));
    QTRY_COMPARE(tipSays(h), QString("What it does."));
    QTest::mouseMove(&h.view, middleOf(link));
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, middleOf(link));
    QTRY_COMPARE(m_opened.size(), 2);
    QTest::mouseMove(&h.view, middleOf(h.find("off")));
    QTRY_COMPARE(tipSays(h), QString("Stop it first."));
    // every other kind of control too
    QTest::mouseMove(&h.view, QPoint(10, 10));
    for (const auto &[name, says] : {std::pair("copy", "Copy the address"), std::pair("on", "Runs it now"), std::pair("sure", "It can't come back"), std::pair("row", "A long subtitle that is cut off")}) {
        qobject_cast<QQuickItem *>(h.find(name))->forceActiveFocus(Qt::TabFocusReason);
        QTRY_COMPARE(tipSays(h), QString(says));
    }
    // Esc closes a note alone, the window's own Esc shortcut after it
    const int escapes = h.view.rootObject()->property("escapes").toInt();
    help->forceActiveFocus(Qt::TabFocusReason);
    QTRY_COMPARE(tipSays(h), QString("What it does."));
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QTRY_COMPARE(tipSays(h), QString());
    QCOMPARE(h.view.rootObject()->property("escapes").toInt(), escapes);
    QTest::keyClick(&h.view, Qt::Key_Escape);
    QCOMPARE(h.view.rootObject()->property("escapes").toInt(), escapes + 1);
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The app's own words stay short: 60 characters in a tooltip, 200 behind a help icon. And
// every tooltip is a Tip, but the context gauge's panel.
void SwitchboardTests::tipTextsAreShort() {
    const QDir src(QFileInfo(QFINDTESTDATA("../src/tip.h")).path());
    static const QRegularExpression start("^\\s*(?:.*?[;{]\\s*)?(tip|Tip\\.text|linkTip|hint|help|blurb):\\s(.*)$"), infoText("InfoTip \\{.*?\\btext: (.*)$"),
        more("^\\s*[:?+]\\s"), said("qsTr\\(\"((?:[^\"\\\\]|\\\\.)*)\""), own("\\bToolTip\\b");
    QStringList wrong;
    int seen = 0;
    for (const QString &name : src.entryList({"*.qml"})) {
        QFile f(src.filePath(name));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QStringList lines = QString::fromUtf8(f.readAll()).split('\n');
        for (int i = 0; i < lines.size(); ++i) {
            if (name != "ContextGauge.qml" && name != "TipPopup.qml" && own.match(lines[i]).hasMatch())
                wrong << QString("%1:%2: a ToolTip of its own").arg(name).arg(i + 1);
            const auto info = infoText.match(lines[i]);
            const auto m = info.hasMatch() ? info : start.match(lines[i]);
            if (!m.hasMatch())
                continue;
            const bool note = info.hasMatch() || QStringList{"hint", "help"}.contains(m.captured(1));
            QString value = m.captured(info.hasMatch() ? 1 : 2);
            for (int j = i + 1; j < lines.size() && more.match(lines[j]).hasMatch(); ++j)
                value += lines[j];
            for (auto it = said.globalMatch(value); it.hasNext();) {
                const QString text = it.next().captured(1);
                ++seen;
                if (text.size() > (note ? 200 : m.captured(1) == "blurb" ? 90 : 60))
                    wrong << QString("%1:%2: %3 characters: %4").arg(name).arg(i + 1).arg(text.size()).arg(text);
            }
        }
    }
    QVERIFY(seen > 200);
    QVERIFY2(wrong.isEmpty(), qPrintable(wrong.join("\n")));
}
