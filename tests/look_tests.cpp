#include "switchboard_tests.h"

// A destructive button that asks again: a double click only arms it; a second click
// after a moment does it.
void SwitchboardTests::confirmButtonIgnoresADoubleClick() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    Theme theme;
    Backend backend("http://127.0.0.1:1");
    QQuickView view;
    view.engine()->addImageProvider("icon", new IconProvider);
    view.rootContext()->setContextProperty("theme", &theme);
    view.rootContext()->setContextProperty("backend", &backend);
    view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    view.setResizeMode(QQuickView::SizeRootObjectToView);
    view.setSource(QUrl("qrc:/ConfirmButton.qml"));
    QCOMPARE(view.status(), QQuickView::Ready);
    view.resize(220, 40);
    view.show();
    QVERIFY(QTest::qWaitForWindowExposed(&view));
    QObject *button = view.rootObject();
    QSignalSpy confirmed(button, SIGNAL(confirmed()));
    const QPoint at(110, 20);
    QTest::mouseMove(&view, at);
    QTest::mouseClick(&view, Qt::LeftButton, {}, at);
    QTest::qWait(120);
    QTest::mouseClick(&view, Qt::LeftButton, {}, at); // the second click of a double click
    QCOMPARE(confirmed.count(), 0);
    QVERIFY(button->property("armed").toBool());
    QTest::qWait(600);
    QTest::mouseClick(&view, Qt::LeftButton, {}, at);
    QCOMPARE(confirmed.count(), 1);
}

// A link shows the pointing hand under the mouse, a web page's and a chat's alike, in an
// answer (under the hover area of its copy button), an agent's message and the advice; off
// the link the text keeps its own cursor. Checked on the window's cursor: what the user sees.
void SwitchboardTests::linksShowThePointingHand() {
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    QmlHarness h(760, 600);
    auto *md = new Markdown(&h.theme);
    md->setParent(&h.view);
    md->setChatTitles({{"t1b35c7a398", "Fix Android JDK setup"}});
    h.view.rootContext()->setContextProperty("markdown", md);
    h.backend.m_chat.apply(ev(1, "assistant_text", {{"message_id", "msg_a"},
        {"text", "Plain words first, then [the docs](https://example.invalid/docs) and the chat t1b35c7a398 to read."}}));
    h.backend.m_chat.apply(ev(2, "agent_message", {{"from", "lead"}, {"to", "h1"}, {"kind", "task"},
        {"text", "Plain words first, see [the spec](https://example.invalid/spec) or t1b35c7a398."}}));
    h.backend.m_chat.apply(ev(3, "advice", {{"situation", "plan"}, {"question", "Which way?"},
        {"advice", "Plain words first, read [the guide](https://example.invalid/guide) or t1b35c7a398."}, {"model", "pv/wise"}}));
    QVERIFY2(h.load("import QtQuick\nRectangle { color: Ui.bg; ListView { anchors.fill: parent; anchors.margins: 20; model: backend.chat; delegate: MessageDelegate { columnWidth: 700 } } }"),
             qPrintable(h.warnings.join("\n")));
    QTRY_VERIFY(h.texts().contains("Fix Android JDK setup"));

    // the texts holding a link to href, and a point on that link (in the text's coordinates)
    auto linked = [&](const QString &href) {
        QList<QQuickItem *> out;
        for (QQuickItem *i : itemsNamed(h.view.contentItem(), ""))
            if ((i->inherits("QQuickText") || i->inherits("QQuickTextEdit")) && i->isVisible()
                && i->property("text").toString().contains("href=\"" + href + "\""))
                out << i;
        return out;
    };
    auto linkAt = [](QQuickItem *t, qreal x, qreal y) {
        QString link;
        QMetaObject::invokeMethod(t, "linkAt", Q_RETURN_ARG(QString, link), Q_ARG(qreal, x), Q_ARG(qreal, y));
        return link;
    };
    auto pointOn = [&](QQuickItem *t, const QString &href) -> QPointF {
        for (qreal y = 4; y < t->height(); y += 4)
            for (qreal x = 2; x < t->width(); x += 3)
                if (linkAt(t, x, y) == href)
                    return {x + 3, y}; // (a little into it)
        return {-1, -1};
    };
    auto hoverAt = [&](QQuickItem *t, QPointF p) {
        const QPoint at = t->mapToScene(p).toPoint();
        QTest::mouseMove(&h.view, at + QPoint(1, 0));
        QTest::mouseMove(&h.view, at);
        QTest::qWait(20);
        return h.view.cursor().shape();
    };
    int checked = 0;
    for (const QString href : {QString("https://example.invalid/docs"), QString("https://example.invalid/spec"),
                               QString("https://example.invalid/guide"), QString("chat:t1b35c7a398")}) {
        const QList<QQuickItem *> texts = linked(href);
        QVERIFY2(!texts.isEmpty(), qPrintable(href));
        for (QQuickItem *t : texts) {
            const QPointF on = pointOn(t, href);
            QVERIFY2(on.x() >= 0, qPrintable(href));
            QCOMPARE(linkAt(t, on.x(), on.y()), href);
            QVERIFY2(hoverAt(t, on) == Qt::PointingHandCursor, qPrintable(href + " in " + t->metaObject()->className()));
            // off the link, on the plain words the message starts with: not the hand
            QVERIFY(linkAt(t, 6, 6).isEmpty());
            const Qt::CursorShape off = hoverAt(t, {6, 6});
            QVERIFY2(off != Qt::PointingHandCursor, qPrintable(href + " off the link"));
            if (t->inherits("QQuickTextEdit"))
                QCOMPARE(off, Qt::IBeamCursor); // (selectable text keeps its I-beam)
            ++checked;
        }
    }
    QCOMPARE(checked, 6); // three web links, a chat link in each of the three messages
    hoverAt(linked("chat:t1b35c7a398").first(), pointOn(linked("chat:t1b35c7a398").first(), "chat:t1b35c7a398"));
    h.shot("links-pointing-hand");
    QVERIFY2(h.warnings.filter("MessageDelegate").isEmpty() && h.warnings.filter("LinkCursor").isEmpty(), qPrintable(h.warnings.join("\n")));
}

// click closes the dialog.
// A thumbnail draws its picture under Qt Quick's software renderer too (the harness's, and a
// computer without a GPU's): the rounded corners' MultiEffect draws nothing there, so the
// plain image shows instead of an empty tile.
void SwitchboardTests::roundedImageShowsUnderSoftwareRenderer() {
    QTemporaryDir dir;
    QImage pic(64, 64, QImage::Format_RGB32);
    pic.fill(QColor(200, 40, 40));
    const QString path = dir.path() + "/red.png";
    QVERIFY(pic.save(path));
    QmlHarness h(200, 200);
    QVERIFY2(h.load(QString("import QtQuick\nRectangle { color: \"white\"; RoundedImage { objectName: \"ri\"; x: 50; y: 50; width: 100; height: 100; source: \"%1\" } }")
                        .arg(QUrl::fromLocalFile(path).toString()).toUtf8()),
             qPrintable(h.warnings.join("\n")));
    QObject *ri = h.find("ri");
    QVERIFY(ri);
    QTRY_COMPARE(ri->property("status").toInt(), 1); // (Image.Ready)
    QTRY_VERIFY_WITH_TIMEOUT(QColor(h.view.grabWindow().pixel(100, 100)).red() > 180 &&
                                 QColor(h.view.grabWindow().pixel(100, 100)).green() < 80, 3000);
}

// An unnamed CloseButton still names its parts: the fallback prefix keeps a global part
// search from matching a bare "Wash"/"Icon".
void SwitchboardTests::closeButtonPartsFallbackWhenUnnamed() {
    QmlHarness h(200, 200);
    QVERIFY2(h.load("import QtQuick\nItem { width: 200; height: 200; CloseButton { } }"), qPrintable(h.warnings.join("\n")));
    QVERIFY(!itemsNamed(h.view.contentItem(), "closeButtonWash").isEmpty());
    QVERIFY(!itemsNamed(h.view.contentItem(), "closeButtonIcon").isEmpty());
    QVERIFY(itemsNamed(h.view.contentItem(), "Wash").isEmpty()); // (not the degraded bare name)
    QVERIFY(itemsNamed(h.view.contentItem(), "Icon").isEmpty());
}

// Icons come from the bundle, tinted; names can't reach outside it.
void SwitchboardTests::iconsAreTintedAndContained() {
    const QByteArray svg = IconProvider::tinted("check/ff8800");
    QVERIFY(svg.contains("#ff8800"));
    QVERIFY(!svg.contains("currentColor"));
    QVERIFY(IconProvider::tinted("check/80ff8800").contains("opacity=\"0.502\""));
    QVERIFY(IconProvider::tinted("check/80ff8800").contains("#ff8800"));
    QVERIFY(IconProvider::tinted("../Main/ff8800").isEmpty());
    QVERIFY(IconProvider::tinted("nope-not-an-icon/000000").isEmpty());
    QVERIFY(!IconProvider::tinted("check/\"><script>").contains("script"));
    QImage img = IconProvider().requestImage("check/ffffff", nullptr, {32, 32});
    QCOMPARE(img.size(), QSize(32, 32));
}

// The app's mark is the launcher's icon itself (pkgbuild/switchboard.svg, bundled as is):
// the window's icon when the package isn't installed, and AppIcon on the app's screens, in
// its own colours whatever the theme.
void SwitchboardTests::theAppIconIsTheLaunchersIcon() {
    QFile bundled(":/switchboard.svg"), source(QStringLiteral(FIXTURES) + "/../../pkgbuild/switchboard.svg");
    QVERIFY(bundled.open(QIODevice::ReadOnly) && source.open(QIODevice::ReadOnly));
    QCOMPARE(bundled.readAll(), source.readAll());
    const QImage window = QIcon(":/switchboard.svg").pixmap(64, 64).toImage();
    QCOMPARE(window.size(), QSize(64, 64));
    QCOMPARE(window.pixelColor(6, 32), QColor("#7aa2f7"));
    QmlHarness h(200, 120);
    QVERIFY2(h.load("import QtQuick\nRectangle { color: \"#ffffff\"; AppIcon { objectName: \"mark\"; x: 20; y: 20; size: 64 } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *mark = h.find("mark");
    QVERIFY(mark);
    QTRY_COMPARE(mark->property("status").toInt(), 1); // Image.Ready
    QCOMPARE(mark->property("width").toInt(), 64);
    const QImage shown = h.view.grabWindow();
    QCOMPARE(shown.pixelColor(26, 52), QColor("#7aa2f7")); // the tile, not the theme's accent
    QCOMPARE(shown.pixelColor(10, 10), QColor("#ffffff"));
    QVERIFY(h.warnings.isEmpty());
    h.shot("app-icon");
}

void SwitchboardTests::themeReadsPalette() {
    QTemporaryDir dir;
    QDir(dir.path()).mkpath("theme");
    QFile colors(dir.path() + "/theme/colors.toml");
    QVERIFY(colors.open(QIODevice::WriteOnly));
    colors.write("accent = \"#112233\"\nbackground = \"#010203\"\nred = \"#ff0000\"\n");
    colors.close();
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#112233"));
    QCOMPARE(theme.background(), QString("#010203"));
    QCOMPARE(theme.red(), QString("#ff0000"));
    QCOMPARE(theme.green(), QString("#9ece6a")); // fallback
}

// The dock's open-request count (the header's badge before it) on accents from yellow to
// blue, on a dark and a light theme: it reads on the pill at rest and on the selected
// pill's accent fill, where it takes the accent (darkened on a light theme until it reads:
// a yellow accent on white doesn't). SB_SHOTS for pictures.
void SwitchboardTests::dockCountReadsOnAnyAccent() {
    QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
    const QString dark = "background = \"#1a1b26\"\nlighter_background = \"#24283b\"\ndark_background = \"#13141c\"\n"
                         "foreground = \"#a9b1d6\"\nbright_foreground = \"#c0caf5\"\n";
    const QString light = "background = \"#fafafa\"\nlighter_background = \"#ffffff\"\ndark_background = \"#eeeeee\"\n"
                          "foreground = \"#383a42\"\nbright_foreground = \"#101010\"\nmuted = \"#c8c8c8\"\ndark_foreground = \"#808080\"\n";
    const QList<std::tuple<QString, QString, QString>> cases{
        {"yellow-dark", dark, "#FFD60A"}, {"blue-dark", dark, "#3B82F6"},
        {"royal-dark", dark, "#2563EB"}, {"blue-light", light, "#3B82F6"},
        {"yellow-light", light, "#FFD60A"}};
    for (const auto &[name, palette, accent] : cases) {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QFile f(dir.path() + "/theme/colors.toml");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write((palette + "accent = \"" + accent + "\"\n").toUtf8());
        f.close();
        Theme theme(dir.path());
        Markdown md(&theme);
        PreviewSandbox preview;
        Clipboard clipboard;
        Backend backend("http://127.0.0.1:1");
        backend.m_threads.insert("main", QVariantMap{{"id", "main"}, {"project_id", "pj"}, {"parent_id", ""}, {"kind", "orchestrator"}, {"role", "coordinator"},
                                                     {"title", "Demo"}, {"status", "idle"}, {"created", 1}, {"branch", ""}});
        backend.m_projects = {QVariantMap{{"id", "pj"}, {"name", "Demo"}}};
        backend.m_projectId = "pj";
        backend.m_threadId = "main";
        backend.m_chat.apply(ev(1, "assistant_text", {{"message_id", "msg_a"}, {"text", "Opened the pull request."}}));
        backend.m_pulls = {QVariantMap{{"thread_id", "main"}, {"repo", "app"}, {"number", 9}, {"state", "open"}, {"title", "T"}}};
        QQuickView view;
        QStringList warnings;
        QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) { for (const auto &w : ws) warnings << w.toString(); });
        view.engine()->addImageProvider("icon", new IconProvider);
        view.rootContext()->setContextProperty("theme", &theme);
        view.rootContext()->setContextProperty("backend", &backend);
        view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
        view.rootContext()->setContextProperty("markdown", &md);
        view.rootContext()->setContextProperty("preview", &preview);
        view.rootContext()->setContextProperty("clipboard", &clipboard);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl("qrc:/ChatPane.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(900, 200);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        emit backend.threadSelected();
        emit backend.threadChanged();
        QQuickItem *pill = nullptr;
        QTRY_VERIFY((pill = itemsNamed(view.contentItem(), "dockPulls").value(0)) && pill->isVisible());
        const QColor bg = theme.property("background").value<QColor>();
        auto count = [&]() -> QQuickItem * { // the "1"
            std::function<QQuickItem *(QQuickItem *)> walk = [&](QQuickItem *i) -> QQuickItem * {
                for (QQuickItem *c : i->childItems()) {
                    if (c->inherits("QQuickText") && c->isVisible() && c->property("text").toString() == "1")
                        return c;
                    if (QQuickItem *f = walk(c))
                        return f;
                }
                return nullptr;
            };
            return walk(pill);
        };
        for (const bool selected : {false, true}) {
            view.rootObject()->setProperty("openTab", selected ? "pulls" : "");
            QTRY_COMPARE(pill->property("active").toBool(), selected);
            QTest::qWait(250); // (the colours ease)
            QQuickItem *digits = count();
            QVERIFY(digits);
            const QColor ink = digits->property("color").value<QColor>();
            const QColor fill = over(pill->property("color").value<QColor>(), bg);
            const double c = contrastOf(ink, fill);
            QVERIFY2(c >= 4.45, qPrintable(QString("%1%2: the count %3 on %4 reads at %5:1").arg(name, selected ? " (selected)" : "")
                                              .arg(ink.name(), fill.name()).arg(c, 0, 'f', 2)));
            if (const QString shots = qEnvironmentVariable("SB_SHOTS"); !shots.isEmpty()) {
                QTest::qWait(200);
                view.grabWindow().save(shots + "/dock-count-" + name + (selected ? "-selected" : "") + ".png");
            }
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
}

void SwitchboardTests::themeFallsBack() {
    QTemporaryDir dir;
    Theme theme(dir.path());
    QCOMPARE(theme.accent(), QString("#FFD60A"));
    QCOMPARE(theme.accentForeground(), QString("black"));
}

// Black on light accents, white on the blues (a blue badge with black digits is hard to read).
void SwitchboardTests::accentForegroundIsWhiteOnBlue() {
    const QList<QPair<QString, QString>> cases{
        {"#FFD60A", "black"}, {"#22C55E", "black"}, {"#7AA2F7", "black"}, {"#FFFFFF", "black"},
        {"#3B82F6", "white"}, {"#2563EB", "white"}, {"#1E66F5", "white"}, {"#5E81AC", "white"}, {"#7C3AED", "white"}};
    for (const auto &c : cases) {
        QTemporaryDir dir;
        QVERIFY(QDir(dir.path()).mkpath("theme"));
        QFile f(dir.path() + "/theme/colors.toml");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write(QString("accent = \"%1\"\n").arg(c.first).toUtf8());
        f.close();
        Theme theme(dir.path());
        QVERIFY2(theme.accentForeground() == c.second, qPrintable(c.first + " -> " + theme.accentForeground()));
        // a mid-tone blue is darkened until its white words read
        const QStringList darkened{"#3B82F6", "#5E81AC"};
        QCOMPARE(theme.accent() != c.first, darkened.contains(c.first));
    }
}

// Themes for the look's tests: Omarchy's default, a light one, one of black and white, and one
// whose own small print and tints can't be read on its grounds.
QHash<QString, QByteArray> SwitchboardTests::lookThemes() {
    return {{"default", ""}, {"light", paletteToml("light")},
            {"older", "accent = \"#1e66f5\"\nforeground = \"#4c4f69\"\nbackground = \"#eff1f5\"\ncolor1 = \"#d20f39\"\ncolor2 = \"#40a02b\"\n"
                      "color3 = \"#df8e1d\"\ncolor4 = \"#1e66f5\"\ncolor5 = \"#ea76cb\"\ncolor6 = \"#179299\"\n"},
            {"contrast", "accent = \"#ffff00\"\nbackground = \"#000000\"\nlighter_background = \"#101010\"\ndark_background = \"#000000\"\nselection = \"#303030\"\n"
                         "muted = \"#ffffff\"\nforeground = \"#ffffff\"\nbright_foreground = \"#ffffff\"\ndark_foreground = \"#c0c0c0\"\n"},
            {"midtone", "accent = \"#56949f\"\n" + paletteToml("light").replace("accent", "was_accent")},
            {"midtone selection", paletteToml("dark").replace("#283457", "#777777")},
            {"midtone selection, light", paletteToml("light").replace("#ccd0da", "#999999")},
            {"faint", "accent = \"#e5c07b\"\nbackground = \"#fdf6e3\"\nlighter_background = \"#eee8d5\"\ndark_background = \"#f5eed9\"\nselection = \"#e4dcc4\"\n"
                      "muted = \"#d3cbb7\"\nforeground = \"#93a1a1\"\nbright_foreground = \"#839496\"\ndark_foreground = \"#c9c2ae\"\nyellow = \"#e5c07b\"\ngreen = \"#b5bd68\"\n"}};
}

void SwitchboardTests::writeTheme(const QString &dir, const QByteArray &toml) {
    QDir(dir).mkpath("theme");
    QFile colors(dir + "/theme/colors.toml");
    QVERIFY(colors.open(QIODevice::WriteOnly));
    colors.write(toml);
}

// Every corner and text size in the app is one of the design's (Ui.qml): a new number needs a
// place in the scale, not a line of its own.
void SwitchboardTests::lookKeepsToItsScale() {
    // (a capsule or a circle, another item's corner, and a ring a gap away from it)
    static const QRegularExpression corner(R"(^(?:.* \? )?(?:0|Ui\.(?:thumb|row|card|window)Corner|Ui\.cornerFor\(height\)|(?:height|width|side) / 2|height / 4|[\w.]+\.radius(?: \+ \d)?|Math\.min\(Ui\.thumbCorner, width / 3\)|inset \? corner : corner \+ 4)(?: : (?:0|Ui\.\w+Corner|height / 4))?$)");
    static const QRegularExpression radius(R"((?<![\w.])radius: ([^;}\n]+))"), size(R"(ixelSize: ([^;}\n]+))");
    static const QRegularExpression number(R"((?<![\w.])\d+)");
    QStringList off;
    const QDir src(QString(FIXTURES) + "/../../src");
    for (const QFileInfo &f : src.entryInfoList({"*.qml"})) {
        QFile file(f.filePath());
        QVERIFY(file.open(QIODevice::ReadOnly));
        int n = 0;
        for (const QString &full : QString::fromUtf8(file.readAll()).split('\n')) {
            ++n;
            const QString line = full.section("//", 0, 0);
            for (auto it = radius.globalMatch(line); it.hasNext();) {
                const QString v = it.next().captured(1).trimmed();
                if (!f.fileName().startsWith("SoftShadow") && !corner.match(v).hasMatch())
                    off << QString("%1:%2 radius: %3").arg(f.fileName()).arg(n).arg(v);
            }
            for (auto it = size.globalMatch(line); it.hasNext();) {
                const QString v = it.next().captured(1).trimmed();
                if (number.match(QString(v).remove("=== 0")).hasMatch())
                    off << QString("%1:%2 pixelSize: %3").arg(f.fileName()).arg(n).arg(v);
            }
        }
    }
    QVERIFY2(off.isEmpty(), qPrintable(off.join("\n")));
}

// Everything the app writes in reads on every ground it stands on (WCAG's 4.5:1), in any theme.
void SwitchboardTests::textReadsInEveryTheme() {
    const auto lum = [](const QColor &c) {
        const auto f = [](double v) { return v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4); };
        return .2126 * f(c.redF()) + .7152 * f(c.greenF()) + .0722 * f(c.blueF());
    };
    const auto themes = lookThemes();
    for (auto it = themes.begin(); it != themes.end(); ++it) {
        QTemporaryDir dir;
        writeTheme(dir.path(), it.value());
        Theme theme(dir.path());
        QmlHarness h(200, 200);
        h.view.rootContext()->setContextProperty("theme", &theme);
        QVERIFY2(h.load("import QtQuick\nItem {}"), qPrintable(h.warnings.join("\n")));
        const auto color = [&](const char *name) { return h.eval(h.view.rootObject(), (QByteArray(name).startsWith("Qt.") ? QString() : QString("Ui.")) + name).value<QColor>(); };
        const auto over = [](const QColor &under, const QColor &fill) { // (Qt.tint)
            const double a = fill.alphaF();
            return QColor::fromRgbF(fill.redF() * a + under.redF() * (1 - a), fill.greenF() * a + under.greenF() * (1 - a), fill.blueF() * a + under.blueF() * (1 - a));
        };
        const QColor fill = color("fill"), hot = color("fillHot");
        const QStringList coloured = {"accentInk", "ok", "warn", "bad", "link", "agent"};
        for (const QString &ink : QStringList{"text", "strong", "muted", "mutedPicked", "mutedChip"} + coloured) {
            const QColor c = color(qPrintable(ink));
            const auto reads = [&](const QColor &ground, const QString &where) {
                const double a = lum(c), b = lum(ground), ratio = (qMax(a, b) + .05) / (qMin(a, b) + .05);
                if (ratio < 4.45)
                    qWarning().noquote() << QString("%1: %2 on %3 is %4:1").arg(it.key(), ink, where).arg(ratio);
                return ratio >= 4.45;
            };
            bool all = true;
            for (const QString &name : {"bg", "surface", "raised", "selection", "glassWorst"}) {
                const QColor g = color(qPrintable(name));
                const bool plain = name != "selection" && name != "glassWorst";
                all &= reads(g, name);
                if (plain) all &= reads(over(g, fill), name + " + fill");
                if (plain && coloured.contains(ink)) { // its own chip
                    all &= reads(over(g, color(qPrintable(QString("chipFill(Ui.%1)").arg(ink)))), name + " + chip");
                    all &= reads(over(over(g, fill), color(qPrintable(QString("chipFill(Ui.%1)").arg(ink)))), name + " + fill + chip");
                }
                if (ink == "muted") continue; // (a picked row's is mutedPicked)
                if (name != "selection") all &= reads(over(g, hot), name + " picked");
                if (ink == "text" || ink == "mutedPicked") continue; // (a chip's are strong and mutedChip)
                if (name == "selection" || plain) all &= reads(over(name == "selection" ? g : over(g, hot), fill), name + " picked + fill");
                if (plain) all &= reads(over(over(g, fill), hot), name + " + fill picked");
            }
            QVERIFY(all);
        }
        if (it.key().startsWith("midtone selection")) QVERIFY(color("muted") != color("text"));
        // a button's words, at rest, under the pointer and pressed
        for (const auto &[ink, fill] : {std::pair("accentText", "accent"), std::pair("bg", "bad")})
            for (const char *by : {"1", "1.08", "1.15"}) {
                const double a = lum(color(ink)), b = lum(color(qPrintable(QString("stepped(Ui.%1, Ui.%2, %3)").arg(fill, ink, by))));
                const double label = (qMax(a, b) + .05) / (qMin(a, b) + .05);
                QVERIFY2(label >= 4.45, qPrintable(QString("%1: words on %2 at %3 are %4:1").arg(it.key(), fill, by).arg(label)));
            }
        QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
    }
    // a theme that already reads is left as it is
    QmlHarness h(200, 200);
    QVERIFY(h.load("import QtQuick\nItem {}"));
    QCOMPARE(h.eval(h.view.rootObject(), "Ui.strong").value<QColor>().name(), h.theme.strong());
}

// The sidebar lets the desktop through only while Hyprland blurs it.
void SwitchboardTests::sidebarFollowsTheCompositorsBlur() {
    QTemporaryDir dir;
    const QString hyprctl = dir.path() + "/hyprctl";
    const auto answer = [&](const QByteArray &json) {
        QFile f(hyprctl + ".new");
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("#!/bin/sh\ntest \"$3\" = decoration:blur:enabled && echo '" + json + "'\n");
        f.close();
        f.setPermissions(f.permissions() | QFileDevice::ExeOwner);
        QCOMPARE(std::rename(qPrintable(f.fileName()), qPrintable(hyprctl)), 0);
    };
    answer("{\"int\": 1}");
    Theme theme(dir.path(), nullptr, hyprctl);
    QVERIFY(!theme.blur());
    QmlHarness h(200, 200);
    h.view.rootContext()->setContextProperty("theme", &theme);
    QVERIFY(h.load("import QtQuick\nItem {}"));
    const auto alpha = [&] { return h.eval(h.view.rootObject(), "Ui.sidebarGlass").value<QColor>().alphaF(); };
    QTRY_VERIFY(theme.blur() && alpha() < 1);
    answer("{\"int\": 0}");
    QTRY_VERIFY(!theme.blur() && alpha() == 1);
    answer("{\"bool\": true}"); // (a newer Hyprland's words)
    QTRY_VERIFY(theme.blur() && alpha() < 1);
    // ---- the user's switch (Settings › Chat): both kinds at once, and kept
    theme.setTranslucent(false);
    QVERIFY(!theme.blur() && theme.blurs() && alpha() == 1);
    QVERIFY(!h.eval(h.view.rootObject(), "Ui.glass").toBool());
    QVERIFY(!Theme(dir.path()).translucent());
    theme.setTranslucent(true);
    QVERIFY(theme.blur() && alpha() < 1 && h.eval(h.view.rootObject(), "Ui.glass").toBool());
    answer("{\"bool\": false}");
    QTRY_VERIFY(!theme.blur() && alpha() == 1);
}

// The components' page (Components.qml) in each theme. SB_SHOTS saves components-<theme>.png;
// with SB_SHOTS_GPU its menu and dialog are blurred, else solid.
void SwitchboardTests::componentsPage() {
    const QString shots = qEnvironmentVariable("SB_SHOTS");
    const bool gpu = !qEnvironmentVariableIsEmpty("SB_SHOTS_GPU");
    const auto themes = lookThemes();
    for (auto it = themes.begin(); it != themes.end(); ++it) {
        QTemporaryDir dir;
        writeTheme(dir.path(), it.value());
        Theme theme(dir.path());
        Backend backend("http://127.0.0.1:1");
        QQmlApplicationEngine engine;
        QStringList warnings;
        QObject::connect(&engine, &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
            for (const auto &w : ws)
                warnings << w.toString();
        });
        engine.addImageProvider("icon", new IconProvider);
        engine.rootContext()->setContextProperty("theme", &theme);
        engine.rootContext()->setContextProperty("backend", &backend);
        engine.load(QUrl::fromLocalFile(QString(FIXTURES) + "/../Components.qml"));
        QVERIFY2(!engine.rootObjects().isEmpty(), qPrintable(warnings.join("\n")));
        auto *w = qobject_cast<QQuickWindow *>(engine.rootObjects().first());
        QVERIFY(QTest::qWaitForWindowExposed(w));
        QObject *menu = w->findChild<QObject *>("menuGlass");
        QVERIFY(menu);
        QTRY_COMPARE(menu->property("blurred").toBool(), gpu);
        QTest::qWait(300);
        if (!shots.isEmpty()) {
            QDir().mkpath(shots);
            QVERIFY(w->grabWindow().save(shots + "/components-" + it.key() + ".png"));
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
}

// Transcript cards: a short one (the error, the helper) has a card's corners, not a pill's; the
// advice card is the agents' magenta; the inline video is rounded by a mask. Pictures with
// SB_SHOTS (cards[-<SB_SHOT_TAG>].png; SB_SHOTS_GPU=1 under xvfb-run -platform xcb: the
// video's masked corners, which the software renderer leaves square).
void SwitchboardTests::transcriptCardCorners() {
    const QString dir = qEnvironmentVariable("SB_SHOTS");
    const QString tag = qEnvironmentVariable("SB_SHOT_TAG");
    const bool gpu = !qEnvironmentVariableIsEmpty("SB_SHOTS_GPU");
    QQuickWindow::setGraphicsApi(gpu ? QSGRendererInterface::OpenGL : QSGRendererInterface::Software);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    MockGitHost host;
    QHash<QString, QByteArray> blobs;
    const QString poster(64, 'e');
    { // (the poster: a terminal's frame, a recording's first)
        QImage img(1280, 800, QImage::Format_RGB32);
        img.fill(QColor("#11141c"));
        QPainter p(&img);
        QFont f("monospace");
        f.setPixelSize(30);
        p.setFont(f);
        const QList<std::pair<QString, QColor>> lines{
            {"$ go test -race ./internal/blob/...", QColor("#c8d0e0")},
            {"==================", QColor("#6b7389")},
            {"WARNING: DATA RACE", QColor("#f7768e")},
            {"Write at 0x00c0001a2030 by goroutine 8:", QColor("#c8d0e0")},
            {"  internal/blob.(*Store).Put()", QColor("#e0af68")},
            {"      store.go:41 +0x8c", QColor("#6b7389")},
            {"Previous write by goroutine 7:", QColor("#c8d0e0")},
            {"  internal/blob.(*Store).Put()", QColor("#e0af68")},
            {"      store.go:41 +0x8c", QColor("#6b7389")},
            {"--- FAIL: TestConcurrentPut (0.02s)", QColor("#f7768e")},
            {"FAIL", QColor("#f7768e")}};
        for (int i = 0; i < lines.size(); ++i) {
            p.setPen(lines[i].second);
            p.drawText(60, 90 + i * 56, lines[i].first);
        }
        p.end();
        QByteArray png;
        QBuffer buf(&png);
        buf.open(QIODevice::WriteOnly);
        img.save(&buf, "PNG");
        blobs.insert(poster, png);
    }
    serveBlobs(host, blobs);
    QTemporaryDir themeDir;
    QDir(themeDir.path()).mkpath("theme");
    QFile colors(themeDir.path() + "/theme/colors.toml");
    QVERIFY(colors.open(QIODevice::WriteOnly));
    colors.write(paletteToml("dark"));
    colors.close();
    {
        Theme theme(themeDir.path());
        Markdown md(&theme);
        PreviewSandbox preview;
        Clipboard clipboard;
        Backend backend(host.url());
        backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "orchestrator"}, {"status", "idle"}});
        QQuickView view;
        QStringList warnings;
        QObject::connect(view.engine(), &QQmlEngine::warnings, [&](const QList<QQmlError> &ws) {
            for (const auto &w : ws)
                warnings << w.toString();
        });
        backend.setEngine(view.engine());
        view.engine()->addImageProvider("icon", new IconProvider);
        for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
                 {"theme", &theme}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", &md}, {"preview", &preview}, {"clipboard", &clipboard}})
            view.rootContext()->setContextProperty(name, obj);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl("qrc:/ChatPane.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(1000, 1250);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        backend.m_chat.setTidy(true);
        auto e = [](int id, const char *type, const QVariantMap &p) {
            return QVariantMap{{"id", id}, {"thread_id", "t1"}, {"type", type}, {"payload", p}, {"ts", 1700000000 + id}};
        };
        backend.m_chat.load({
            e(1, "user_message", {{"text", "Why do the blob store tests panic since this morning?"}}),
            e(2, "advice", {{"situation", "stuck"}, {"question", "The blob store panics on the first Put: where should the map be made?"},
                            {"advice", "**Initialise the map** in `NewStore`, not lazily in `Put`: two writers race on the nil map.\n\nThen rerun `go test ./internal/blob/...` with `-race`."},
                            {"model", "pv/wise"}, {"ms", 4200}}),
            e(3, "subagent_started", {{"child", "th_fix"}, {"role", "coder"}, {"title", "Fix the blob store race"}, {"model", "pv/fast"}, {"task", "Make the map in NewStore"}}),
            e(4, "media", {{"sha", QString(64, 'd')}, {"name", "blob-race.mp4"}, {"mime", "video/mp4"}, {"caption", "The race, before the fix"},
                           {"poster", QVariantMap{{"sha", poster}, {"w", 1280}, {"h", 800}}}}),
            e(5, "error", {{"message", "The model's provider refused the request: rate limited."}}),
        });
        backend.m_threadId = "t1";
        emit backend.threadSelected();
        QTRY_VERIFY(itemsNamed(view.contentItem(), "videoPoster").value(0) && itemsNamed(view.contentItem(), "videoPoster").value(0)->isVisible());
        if (!dir.isEmpty()) {
            QDir().mkpath(dir);
            QVERIFY(view.grabWindow().save(dir + QString("/cards%1.png").arg(tag.isEmpty() ? "" : "-" + tag)));
        }
        QQuickItem *video = itemsNamed(view.contentItem(), "videoPoster").value(0);
        QVERIFY(video);
        video = video->parentItem();
        QCOMPARE(video->property("radius").toReal(), 14.0);
        QCOMPARE(video->property("layer").value<QObject *>()->property("enabled").toBool(), gpu);
        // the card a text is on: its nearest rounded, card-wide rectangle
        QList<QQuickItem *> items;
        for (QList<QQuickItem *> todo{view.contentItem()}; !todo.isEmpty();) {
            QQuickItem *i = todo.takeLast();
            items << i;
            todo << i->childItems();
        }
        auto cardOf = [&](const QString &text) -> QQuickItem * {
            for (QQuickItem *i : items) {
                if (!i->isVisible() || !i->property("text").toString().contains(text))
                    continue;
                for (QQuickItem *p = i->parentItem(); p; p = p->parentItem())
                    if (QString(p->metaObject()->className()).startsWith("QQuickRectangle") && p->width() > 300 && p->property("radius").toReal() > 0)
                        return p;
            }
            return nullptr;
        };
        for (const QString &text : {QString("rate limited"), QString("Fix the blob store race"), QString("Consulted the advisor: stuck")}) {
            QQuickItem *card = cardOf(text);
            QVERIFY2(card, qPrintable(text));
            const qreal r = card->property("radius").toReal();
            QVERIFY2(r == (card->height() < 44 ? 8 : 14),
                     qPrintable(QString("%1: radius %2 at %3 px high").arg(text).arg(r).arg(card->height())));
        }
        // (its tinted ground has no edge of the same tint)
        QVERIFY(cardOf("Consulted the advisor: stuck")->property("color").value<QColor>().alpha() > 0);
        QObject *edge = cardOf("Consulted the advisor: stuck")->property("border").value<QObject *>();
        QQmlExpression agent(qmlContext(view.rootObject()), view.rootObject(), "Ui.agent");
        QVERIFY(edge->property("width").toInt() == 0 || edge->property("color").value<QColor>().rgb() != agent.evaluate().value<QColor>().rgb());
        { // a one-line row outside the transcript (FixHelp's command)
            QQmlComponent c(view.engine());
            c.setData("import QtQuick\nFixHelp { x: 120; y: 800; width: 760; command: \"sudo usermod -aG docker $USER\" }", QUrl("qrc:/FixHelpProbe.qml"));
            std::unique_ptr<QObject> o(c.create());
            QVERIFY2(o, qPrintable(c.errorString()));
            qobject_cast<QQuickItem *>(o.get())->setParentItem(view.contentItem());
            QQuickItem *row = nullptr;
            QTRY_VERIFY((row = itemsNamed(view.contentItem(), "fixCommandRow").value(0)) && row->height() > 0);
            QCOMPARE(row->property("radius").toReal(), 8.0);
            if (!dir.isEmpty())
                QVERIFY(view.grabWindow().copy(QRect(100, 780, 800, int(row->height()) + 120)).save(dir + QString("/fixrow%1.png").arg(tag.isEmpty() ? "" : "-" + tag)));
        }
        QVERIFY2(warnings.isEmpty(), qPrintable(warnings.join("\n")));
    }
}
