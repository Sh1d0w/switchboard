#include "switchboard_tests.h"

// The context gauge's hover panel (the approved design B). Hovering the gauge itself — not
// a spot beside it — opens it: the headline, the threshold, the stacked bar in prompt
// order with rounded ends, the rows biggest first at 26 px each, the cache split and the
// meta line; moving away closes it. In both looks (SB_SHOTS keeps the pictures).
// The header's compact form (the speed readout): the gauge icon and the tok/s alone — no
// bar, and the used/size lives in the hover panel; an en dash while nothing decodes.
void SwitchboardTests::contextGaugeCompactReadsTokOnly() {
    GaugeHarness gh("dark");
    QVERIFY(gh.load("{ limit: 256000, context: 131072, tps: 969 }", "compact: true; x: 40; y: 40"));
    auto *text = qobject_cast<QQuickItem *>(gh.h.find("ctxText"));
    QVERIFY(text);
    QVERIFY(gh.gauge()->isVisible());
    QCOMPARE(text->property("text").toString(), QString("969 tok/s"));
    QVERIFY(gh.load("{ limit: 256000, context: 131072, tps: 0 }", "compact: true; x: 40; y: 40"));
    text = qobject_cast<QQuickItem *>(gh.h.find("ctxText"));
    QVERIFY(text);
    QCOMPARE(text->property("text").toString(), QString::fromUtf8("–"));
}

void SwitchboardTests::contextGaugePanelShowsBreakdown() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); // grouped headline numbers
    for (const QString look : {"dark", "light"}) {
        GaugeHarness g(look);
        QVERIFY2(g.load(gaugeFixture), qPrintable(g.h.warnings.join("\n")));
        // a spot away from the gauge opens nothing
        QTest::mouseMove(&g.h.view, QPoint(700, 600));
        QTest::qWait(700);
        QVERIFY(!g.tip()->property("visible").toBool());
        QVERIFY2(g.open(), "hovering the gauge didn't open the panel");
        const QString shown = g.h.texts(g.panel());
        QVERIFY2(shown.contains("89,400") && shown.contains("/ 200,000 tokens") && shown.contains("45%"), qPrintable(shown));
        QVERIFY2(shown.contains("summarises at ≈185k"), qPrintable(shown));
        QVERIFY2(shown.contains("≈66k of the input came from cache · ≈22k new"), qPrintable(shown));
        for (const QString &want : {QString("Conversation"), QString("≈54.2k"), QString("61%"),
                                    QString("Tool results"), QString("≈12.4k"), QString("14%"),
                                    QString("Agent tools"), QString("≈9.5k"), QString("11%"),
                                    QString("Instructions (AGENTS.md, memory)"), QString("≈6.8k"), QString("8%"),
                                    QString("Switchboard & MCP tools"), QString("≈3.4k"), QString("4%"),
                                    QString("System prompt"), QString("≈1.9k"), QString("2%"),
                                    QString("Last answer"), QString("1.2k"), QString("1%")})
            QVERIFY2(shown.contains(want), qPrintable(want + " missing from:\n" + shown));
        QVERIFY2(!shown.contains("≈1.2k"), "the last answer is the vendor's exact count: no ≈");
        QVERIFY2(shown.contains("58 tok/s · first token 1.2 s · summarised 1×"), qPrintable(shown));
        // the rows: biggest first, 26 px each
        QList<QQuickItem *> rows = itemsNamed(g.panel(), "ctxRow");
        std::sort(rows.begin(), rows.end(), [](QQuickItem *a, QQuickItem *b) { return a->y() < b->y(); });
        QStringList keys;
        for (QQuickItem *r : rows) {
            QCOMPARE(r->height(), 26.0);
            keys << r->property("key").toString();
        }
        QCOMPARE(keys, QStringList({"conversation", "tool_results", "agent_tools", "instructions", "mcp_tools", "system", "last_answer"}));
        // every text in a row shows whole: the longest name, "Instructions (AGENTS.md, memory)"
        // (218.6 px at 13 px in the test font) fits the 221 px a 440 px panel leaves it; a wider
        // font widens the panel
        for (QQuickItem *r : rows)
            for (QQuickItem *c : r->childItems())
                if (c->inherits("QQuickText")) {
                    const qreal need = c->implicitWidth(), have = c->width();
                    QVERIFY2(need <= have + 0.5, qPrintable(c->property("text").toString() + QString(": needs %1 px, has %2").arg(need).arg(have)));
                }
        // the stacked bar: prompt order, filling the width, rounded at its two ends only
        QList<QQuickItem *> segs = itemsNamed(g.panel(), "ctxSeg");
        std::sort(segs.begin(), segs.end(), [](QQuickItem *a, QQuickItem *b) { return a->x() < b->x(); });
        keys.clear();
        qreal width = 0;
        for (QQuickItem *seg : segs) {
            keys << seg->property("key").toString();
            width += seg->width();
        }
        QCOMPARE(keys, QStringList({"system", "instructions", "agent_tools", "mcp_tools", "conversation", "tool_results", "last_answer"}));
        // (the panel's inner width: 440 - 2 × 16 in the test font, more where a name needs it)
        const qreal inner = g.gauge()->property("innerW").toReal();
        QVERIFY2(inner >= 408 && qAbs(width - inner) < 0.5, qPrintable(QString("%1 of %2").arg(width).arg(inner)));
        QCOMPARE(segs.first()->property("topLeftRadius").toReal(), 3.5);
        QCOMPARE(segs.first()->property("topRightRadius").toReal(), 0.0);
        QCOMPARE(segs.last()->property("bottomRightRadius").toReal(), 3.5);
        QCOMPARE(segs[3]->property("topLeftRadius").toReal(), 0.0);
        // the three greys stay apart in both looks: Conversation, Instructions, System
        const auto colorOf = [&](const QString &key) {
            for (QQuickItem *seg : segs)
                if (seg->property("key").toString() == key)
                    return seg->property("color").value<QColor>();
            return QColor();
        };
        const int conv = colorOf("conversation").lightness(), instr = colorOf("instructions").lightness(), sys = colorOf("system").lightness();
        QVERIFY2(qAbs(conv - instr) >= 20 && qAbs(instr - sys) >= 20, qPrintable(QString("%1 %2 %3").arg(conv).arg(instr).arg(sys)));
        g.h.shot("context-panel-breakdown-" + look);
        // moving away closes it
        QTest::mouseMove(&g.h.view, QPoint(700, 600));
        QTRY_VERIFY_WITH_TIMEOUT(!g.tip()->property("visible").toBool(), 3000);
    }
    QLocale::setDefault(QLocale::system());
}

// Without a breakdown or a threshold (an older server) the panel keeps the headline and the
// meta line, and hides the category section and the threshold line.
void SwitchboardTests::contextGaugePanelWithoutBreakdown() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    for (const QString look : {"dark", "light"}) {
        GaugeHarness g(look);
        QVERIFY2(g.load("{ limit: 200000, context: 89400, known: true, output: 1240, tps: 58, ttft_ms: 1200, compactions: 1 }"),
                 qPrintable(g.h.warnings.join("\n")));
        QVERIFY(g.open());
        const QString shown = g.h.texts(g.panel());
        QVERIFY2(shown.contains("45%") && shown.contains("58 tok/s"), qPrintable(shown));
        for (const QString &absent : {QString("Conversation"), QString("Instructions (AGENTS.md, memory)"), QString("Agent tools"),
                                      QString("Tool results"), QString("Switchboard & MCP tools"), QString("System prompt"),
                                      QString("Last answer"), QString("summarises at"), QString("starts afresh"), QString("came from cache"),
                                      QString("isn't known")})
            QVERIFY2(!shown.contains(absent), qPrintable(absent + " should be hidden without a breakdown, in:\n" + shown));
        QVERIFY(itemsNamed(g.panel(), "ctxRow").isEmpty());
        g.h.shot("context-panel-no-breakdown-" + look);
    }
    QLocale::setDefault(QLocale::system());
}

// A threshold without a breakdown, and a context size the user hasn't set: the threshold
// line and the hint show, the category section stays hidden.
void SwitchboardTests::contextGaugePanelThresholdWithoutBreakdown() {
    GaugeHarness g("dark");
    QVERIFY2(g.load("{ limit: 200000, context: 89400, known: false, output: 1240, compact_at: 185000, compact_kind: \"summary\" }"),
             qPrintable(g.h.warnings.join("\n")));
    QVERIFY(g.open());
    const QString shown = g.h.texts(g.panel());
    QVERIFY2(shown.contains("summarises at ≈185k"), qPrintable(shown));
    QVERIFY2(shown.contains("The model's context size isn't known: set it in Settings → Models."), qPrintable(shown));
    QVERIFY2(!shown.contains("Conversation") && !shown.contains("came from cache"), qPrintable(shown));
    QVERIFY(itemsNamed(g.panel(), "ctxRow").isEmpty());
}

// A category at 0 keeps its row (as on Android), with no sliver in its share bar, and stays
// out of the stacked bar.
void SwitchboardTests::contextGaugePanelZeroRows() {
    GaugeHarness g("dark");
    QVERIFY2(g.load("{ limit: 200000, context: 49000, known: true, output: 1000, compact_at: 185000,"
                    "  breakdown: { system: 2000, instructions: 7000, agent_tools: 9000, mcp_tools: 0, conversation: 30000, tool_results: 0, cached: 40000, new: 8000 } }"),
             qPrintable(g.h.warnings.join("\n")));
    QVERIFY(g.open());
    const QList<QQuickItem *> rows = itemsNamed(g.panel(), "ctxRow");
    QCOMPARE(rows.size(), 7);
    int zeros = 0;
    for (QQuickItem *r : rows) {
        const QString key = r->property("key").toString();
        if (key != "mcp_tools" && key != "tool_results")
            continue;
        ++zeros;
        const QString row = g.h.texts(r);
        QVERIFY2(row.contains("≈0") && row.contains("0%"), qPrintable(row));
        int fills = 0; // (the share bar's filled part: hidden at 0)
        for (QQuickItem *bar : r->childItems())
            for (QQuickItem *fill : bar->childItems())
                if (fill->inherits("QQuickRectangle") && fill->isVisible())
                    ++fills;
        QCOMPARE(fills, 0);
    }
    QCOMPARE(zeros, 2);
    QStringList stack;
    for (QQuickItem *seg : itemsNamed(g.panel(), "ctxSeg"))
        stack << seg->property("key").toString();
    QVERIFY2(!stack.contains("mcp_tools") && !stack.contains("tool_results") && stack.size() == 5, qPrintable(stack.join(",")));
}

// The coordinator starts afresh at its refresh threshold, long before it would summarise:
// the panel says so (compact_kind "refresh").
void SwitchboardTests::contextGaugePanelCoordinatorWording() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    GaugeHarness g("dark");
    QVERIFY2(g.load("{ limit: 1000000, context: 98000, known: true, output: 800, tps: 41, compact_at: 150000, compact_kind: \"refresh\","
                    "  breakdown: { system: 1866, instructions: 6792, agent_tools: 9485, mcp_tools: 3412, conversation: 61245, tool_results: 14400, cached: 90000, new: 7200 } }"),
             qPrintable(g.h.warnings.join("\n")));
    QVERIFY(g.open());
    const QString shown = g.h.texts(g.panel());
    QVERIFY2(shown.contains("starts afresh at ≈150k") && !shown.contains("summarises at"), qPrintable(shown));
    g.h.shot("context-panel-coordinator");
    QLocale::setDefault(QLocale::system());
}

// The figures' edges: each step starts where the one below would round up into it, on the
// rows (kt, the same rule as Android) and the gauge's own k.
void SwitchboardTests::contextGaugeNumberEdges() {
    GaugeHarness g("dark");
    QVERIFY2(g.load(gaugeFixture), qPrintable(g.h.warnings.join("\n")));
    QQuickItem *gauge = g.gauge();
    auto run = [&](const QString &js) {
        QQmlExpression e(qmlContext(gauge), gauge, js);
        const QString v = e.evaluate().toString();
        return e.hasError() ? e.error().toString() : v;
    };
    const QList<QPair<qint64, QString>> rows{{812, "812"}, {1240, "1.2k"}, {54200, "54.2k"}, {99949, "99.9k"}, {99950, "100k"},
                                              {99999, "100k"}, {150300, "150k"}, {999499, "999k"}, {999500, "1.0M"}, {999999, "1.0M"},
                                              {1240000, "1.2M"}, {9949999, "9.9M"}, {9950000, "10M"}, {12400000, "12M"}};
    for (const auto &[n, want] : rows)
        QCOMPARE(run(QString("kt(%1)").arg(n)), want);
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    for (const auto &[n, want] : QList<QPair<qint64, QString>>{{999499, "999k"}, {999500, "1.0M"}, {999999, "1.0M"}, {9950000, "10M"}})
        QCOMPARE(run(QString("k(%1)").arg(n)), want);
    QLocale::setDefault(QLocale::system());
}

// Under a German locale the gauge's own figures keep a dot, the rows' rule (kt): the
// header, the threshold line, the cache line and the first token's seconds read "1.2M",
// "1.2 s", never "1,2M". Only the headline's full figures are grouped the locale's way
// (which shows the locale is really German here). The figures sit in k's one-decimal
// range (999,500 to 9,950,000), the only one with a decimal to get wrong.
void SwitchboardTests::contextGaugeKeepsADotInAGermanLocale() {
    QLocale::setDefault(QLocale(QLocale::German, QLocale::Germany));
    struct Restore {
        ~Restore() { QLocale::setDefault(QLocale::system()); }
    } restore; // (a failed check returns early)
    GaugeHarness g("dark");
    QVERIFY2(g.load("{ limit: 2000000, context: 1240000, known: true, output: 1240, tps: 58, ttft_ms: 1200, compact_at: 1900000, compact_kind: \"summary\","
                    "  breakdown: { system: 1866, instructions: 6792, agent_tools: 9485, mcp_tools: 3412, conversation: 1205000, tool_results: 12205, cached: 1120000, new: 1117520 } }"),
             qPrintable(g.h.warnings.join("\n")));
    const QString header = g.h.texts(g.gauge());
    QVERIFY2(header.contains("1.2M / 2.0M"), qPrintable(header));
    QVERIFY(g.open());
    const QString shown = g.h.texts(g.panel());
    QVERIFY2(shown.contains("1.240.000"), qPrintable(shown)); // (the headline: German grouping)
    for (const QString &want : {QString("summarises at ≈1.9M"), QString("≈1.1M of the input came from cache · ≈1.1M new"),
                                QString("≈1.2M"), QString("first token 1.2 s")})
        QVERIFY2(shown.contains(want), qPrintable(want + " in:\n" + shown));
    QVERIFY2(!QRegularExpression("\\d,\\d").match(header + "\n" + shown).hasMatch(), qPrintable(header + "\n" + shown));
}

// The cache line: only when something came from cache, its "new" part only when there is any.
void SwitchboardTests::contextGaugePanelCacheLine() {
    const QString base = "{ limit: 200000, context: 49000, known: true, output: 1000,"
                         "  breakdown: { system: 2000, instructions: 7000, agent_tools: 9000, mcp_tools: 1000, conversation: 29000, tool_results: 0, cached: %1, new: %2 } }";
    for (const auto &[cached, fresh, want] : QList<std::tuple<int, int, QString>>{
             {0, 48000, ""}, {40000, 0, "≈40k of the input came from cache"}, {40000, 8000, "≈40k of the input came from cache · ≈8k new"}}) {
        GaugeHarness g("dark");
        QVERIFY2(g.load(base.arg(cached).arg(fresh)), qPrintable(g.h.warnings.join("\n")));
        QVERIFY(g.open());
        const QString shown = g.h.texts(g.panel());
        if (want.isEmpty())
            QVERIFY2(!shown.contains("cache") && !shown.contains(" new"), qPrintable(shown));
        else
            QVERIFY2(shown.split("\n").contains(want), qPrintable(want + " not a line of:\n" + shown));
    }
}

// Open above the gauge (no room below), the panel grows upward when a breakdown arrives
// while it's open: never down over the gauge.
void SwitchboardTests::contextGaugePanelGrowsUpward() {
    GaugeHarness g("dark");
    QVERIFY2(g.load("{ limit: 200000, context: 89400, known: true, output: 1240 }", "x: parent.width - width - 4; y: parent.height - height - 6"),
             qPrintable(g.h.warnings.join("\n")));
    QVERIFY(g.open());
    const qreal before = g.panel()->height();
    QQmlExpression set(qmlContext(g.gauge()), g.gauge(), "stats = " + gaugeFixture);
    set.evaluate();
    QVERIFY2(!set.hasError(), qPrintable(set.error().toString()));
    QTRY_VERIFY(g.panel()->height() > before + 100);
    QTest::qWait(100);
    const QRectF panel = g.panel()->mapRectToScene(QRectF(0, 0, g.panel()->width(), g.panel()->height()));
    const QRectF gauge = g.gauge()->mapRectToScene(QRectF(0, 0, g.gauge()->width(), g.gauge()->height()));
    QVERIFY2(panel.bottom() <= gauge.top(), qPrintable(QString("panel bottom %1, gauge top %2").arg(panel.bottom()).arg(gauge.top())));
    QVERIFY(QRectF(0, 0, g.h.view.width(), g.h.view.height()).contains(panel));
}

// The panel stays inside the window, and never over the gauge (whose hover holds it open):
// at the right edge, and at the bottom right where it goes above the gauge.
void SwitchboardTests::contextGaugePanelStaysInsideTheWindow() {
    for (const QString place : {QString("x: parent.width - width - 4; y: 10"), QString("x: parent.width - width - 4; y: parent.height - height - 6")}) {
        GaugeHarness g("dark");
        QVERIFY2(g.load(gaugeFixture, place), qPrintable(g.h.warnings.join("\n")));
        QVERIFY2(g.open(), qPrintable(place));
        const QRectF panel = g.panel()->mapRectToScene(QRectF(0, 0, g.panel()->width(), g.panel()->height()));
        const QRectF gauge = g.gauge()->mapRectToScene(QRectF(0, 0, g.gauge()->width(), g.gauge()->height()));
        const QRectF window(0, 0, g.h.view.width(), g.h.view.height());
        QVERIFY2(window.contains(panel), qPrintable(place + QString(": panel %1,%2 %3x%4").arg(panel.x()).arg(panel.y()).arg(panel.width()).arg(panel.height())));
        QVERIFY2(!panel.intersects(gauge), qPrintable(place + ": the panel covers the gauge"));
        QTest::qWait(800); // (and it stays open: the hover is still on the gauge)
        QVERIFY(g.tip()->property("visible").toBool());
        g.h.shot(place.contains("parent.height") ? "context-panel-bottom-right" : "context-panel-right-edge");
    }
}

// The chat's part of the panel: its age by the server's clock, ticking, and its models as the
// server orders them, with the agents' part of each; the cost shows in a row's tooltip alone.
// The panel stays open while the pointer is on it.
void SwitchboardTests::contextGaugePanelShowsTheChatsUse() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    for (const QString look : {"dark", "light"}) {
        GaugeHarness g(look, 760, 720);
        g.h.backend.m_providers = {QVariantMap{{"id", "an"}, {"name", "Anthropic"}, {"kind", "anthropic"}, {"has_key", true}}};
        const auto model = [](const char *id, const char *label) { return QVariantMap{{"id", id}, {"provider_id", "an"}, {"name", id}, {"caps", QVariantMap{{"label", label}}}}; };
        g.h.backend.m_models = {model("an/claude-opus-5-6", "Claude Opus 5.6"), model("an/claude-sonnet-5-6", "Claude Sonnet 5.6"), model("an/claude-haiku-5-5", "Claude Haiku 5.5")};
        QVERIFY2(g.load(gaugeFixture), qPrintable(g.h.warnings.join("\n")));
        // created 3 h 24 m ago by the server, whose clock is an hour ahead of this one
        const qint64 now = QDateTime::currentMSecsSinceEpoch(), hour = 3600 * 1000;
        g.gauge()->setProperty("created", double(now + hour - (3 * hour + 24 * 60000 + 5000)));
        QVERIFY(g.open());
        QCOMPARE(g.h.find("chatElapsed")->property("text").toString(), QString("2h 24m")); // (no answer yet: this clock)
        QVERIFY2(!g.h.texts(g.panel()).contains("Tokens by model"), "model rows without the server's figures");
        QVERIFY(itemsNamed(g.panel(), "chatUsageRow").isEmpty());
        const auto used = [](const char *id, double in, double cached, double written, double out, int requests, double cost, double agents) {
            return QVariantMap{{"model_id", id}, {"input", in}, {"cached", cached}, {"cache_write", written}, {"output", out}, {"requests", requests},
                               {"cost", cost}, {"tokens", in + cached + written + out}, {"agents_tokens", agents}};
        };
        g.gauge()->setProperty("usage", QVariantMap{{"skew", double(hour)}, {"agents", 2}, {"partial", false},
            {"models", QVariantList{used("an/claude-opus-5-6", 48200, 5120000, 212000, 61800, 96, 6.4183, 1864000),
                                    used("an/claude-sonnet-5-6", 31500, 1640000, 98400, 27100, 41, 1.3412, 1797000),
                                    used("an/claude-haiku-5-5", 9400, 212000, 18300, 6300, 12, 0, 246000)}}});
        QTRY_COMPARE(g.h.find("chatElapsed")->property("text").toString(), QString("3h 24m"));
        const auto rows = [&] {
            QList<QQuickItem *> all = itemsNamed(g.panel(), "chatUsageRow");
            std::sort(all.begin(), all.end(), [](QQuickItem *a, QQuickItem *b) { return a->y() < b->y(); });
            return all;
        };
        QCOMPARE(rows().size(), 3);
        QCOMPARE(g.h.texts(rows()[0]), QString("Opus 5.6\nagents 1.9M\n5.4M"));
        QCOMPARE(g.h.texts(rows()[1]), QString("Sonnet 5.6\nagents 1.8M\n1.8M"));
        QCOMPARE(g.h.texts(rows()[2]), QString("Haiku 5.5\nagents 246k\n246k"));
        QString shown = g.h.texts(g.panel());
        QVERIFY2(shown.contains("Tokens by model, with 2 agents") && shown.contains("7.5M total"), qPrintable(shown));
        QVERIFY2(!shown.contains("$") && !shown.contains("aren't counted"), qPrintable(shown));
        const QRectF panel = g.panel()->mapRectToScene(QRectF(0, 0, g.panel()->width(), g.panel()->height()));
        QVERIFY(QRectF(0, 0, g.h.view.width(), g.h.view.height()).contains(panel));
        g.h.shot("context-panel-usage-" + look);
        // over the gap onto a row: the panel stays, the row's tooltip has the rest
        const auto tipOf = [&](QQuickItem *row) {
            (void)still(&g.h.view, g.panel()); // (the panel grows with its rows)
            QTest::mouseMove(&g.h.view, row->mapToScene(QPointF(60, row->height() / 2)).toPoint());
            const auto *tip = qobject_cast<Tip *>(qmlAttachedPropertiesObject<Tip>(row, false));
            return tip && QTest::qWaitFor([&] { return tip->open(); }, 4000) ? tip->text() : QString();
        };
        QCOMPARE(tipOf(rows()[0]), QString::fromUtf8("Opus 5.6\nInput 48.2k · output 61.8k\nCache read 5.1M · cache write 212k\n96 requests · $6.42"));
        g.h.shot("context-panel-usage-cost-" + look);
        QTest::qWait(700);
        QVERIFY(g.tip()->property("opened").toBool());
        QCOMPARE(tipOf(rows()[2]), QString::fromUtf8("Haiku 5.5\nInput 9.4k · output 6.3k\nCache read 212k · cache write 18.3k\n12 requests · no cost recorded"));
        // it ticks: the age is of now, not of the answer
        g.gauge()->setProperty("created", g.gauge()->property("created").toDouble() - 60000);
        QTRY_COMPARE(g.h.find("chatElapsed")->property("text").toString(), QString("3h 25m"));
        // many models: the first five, and the others in one row; what isn't counted is said
        QVariantList many;
        for (int i = 0; i < 9; ++i)
            many << used(qPrintable(QString("x/model-%1").arg(i)), 1000 * (9 - i), 0, 0, 0, 1, 0.5, 0);
        g.gauge()->setProperty("usage", QVariantMap{{"skew", double(hour)}, {"agents", 0}, {"partial", true}, {"models", many}});
        QTRY_COMPARE(rows().size(), 6);
        QCOMPARE(g.h.texts(rows()[5]), QString("4 more models\n10.0k"));
        shown = g.h.texts(g.panel());
        QVERIFY2(shown.contains("Tokens by model\n45.0k total") && shown.contains("they aren't counted"), qPrintable(shown));
        // off both, it closes
        QTest::mouseMove(&g.h.view, QPoint(750, 710));
        QTRY_VERIFY_WITH_TIMEOUT(!g.tip()->property("visible").toBool(), 3000);
    }
    QLocale::setDefault(QLocale::system());
}

// After a server restart there are no figures until the chat's next step: the gauge is a dash,
// and its panel has the chat's age and tokens alone; the figures join them as they come.
void SwitchboardTests::contextGaugeWithoutFigures() {
    QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates));
    for (const QString look : {"dark", "light"}) {
        GaugeHarness g(look);
        QVERIFY2(g.load("({})"), qPrintable(g.h.warnings.join("\n")));
        QVERIFY(!g.gauge()->isVisible()); // (no chat)
        g.gauge()->setProperty("compact", true);
        g.gauge()->setProperty("created", double(QDateTime::currentMSecsSinceEpoch() - 41 * 24 * 3600 * 1000LL));
        g.gauge()->setProperty("usage", QVariantMap{{"agents", 0}, {"models", QVariantList{QVariantMap{{"model_id", "x/m"}, {"tokens", 5000}}}}});
        QVERIFY(g.gauge()->isVisible());
        QCOMPARE(g.h.find("ctxText")->property("text").toString(), QString::fromUtf8("–"));
        const auto icon = [&] { return g.h.find("ctxIcon")->property("color").value<QColor>(); };
        const auto ui = [&](const char *name) { return QQmlExpression(qmlContext(g.gauge()), g.gauge(), QString("Ui.%1").arg(name)).evaluate().value<QColor>(); };
        QCOMPARE(icon(), ui("muted"));
        QVERIFY(g.open());
        QCOMPARE(g.h.texts(g.panel()), QString("Elapsed since the chat started\n41d 0h\nTokens by model\n5.0k total\nm\n5.0k"));
        g.h.shot("context-panel-no-figures-" + look);
        g.gauge()->setProperty("stats", QVariantMap{{"context", 42000}, {"limit", 200000}, {"known", true}, {"tps", 58}});
        QTRY_VERIFY(g.h.texts(g.panel()).startsWith("42,000\n/ 200,000 tokens\n21%"));
        QVERIFY(g.h.texts(g.panel()).contains("41d 0h"));
        QCOMPARE(g.h.find("ctxText")->property("text").toString(), QString("58 tok/s"));
        // the icon says how full the context is
        for (const auto &[context, name] : {std::pair{42000, "accentInk"}, {130000, "warn"}, {180000, "bad"}}) {
            g.gauge()->setProperty("stats", QVariantMap{{"context", context}, {"limit", 200000}, {"known", true}, {"tps", 58}});
            QCOMPARE(icon(), ui(name));
            g.h.shot(QString("context-gauge-%1-%2").arg(name, look));
        }
        QVERIFY2(g.h.warnings.isEmpty(), qPrintable(g.h.warnings.join("\n")));
    }
    QLocale::setDefault(QLocale::system());
}

void SwitchboardTests::contextGaugeAgeFormat() {
    GaugeHarness g("dark");
    QVERIFY(g.load(gaugeFixture));
    const auto js = [&](const QString &expr) { return QQmlExpression(qmlContext(g.gauge()), g.gauge(), expr).evaluate().toString(); };
    const qint64 s = 1000, m = 60 * s, h = 60 * m, d = 24 * h;
    for (const auto &[ms, want] : {std::pair<qint64, QString>{-5 * s, "0s"}, {42 * s + 999, "42s"}, {m, "1m 0s"}, {12 * m + 5 * s, "12m 5s"}, {h - 1, "59m 59s"},
                                   {h, "1h 0m"}, {3 * h + 24 * m, "3h 24m"}, {d - 1, "23h 59m"}, {d, "1d 0h"}, {400 * d + 4 * h, "400d 4h"}})
        QCOMPARE(js(QString("age(%1)").arg(ms)), want);
    QCOMPARE(js("total(812)"), QString("812"));
    QCOMPARE(js("total(999499999)"), QString("999M"));
    QCOMPARE(js("total(999500000)"), QString("1.00B"));
    QCOMPARE(js("total(1240000000)"), QString("1.24B"));
}

// The figures are read when the panel opens and as the chat or an agent under it works, not
// more often than the interval, only of a server that has them; another chat starts afresh.
void SwitchboardTests::chatUsageIsReadWhileWatched() {
    MockGitHost host;
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path.endsWith("/whoami")) {
            body = R"({"version":"dev","chat_usage":true})";
            return true;
        }
        if (!r.path.endsWith("/usage/summary"))
            return false;
        body = QJsonDocument(QJsonObject{{"created", 1}, {"now", double(QDateTime::currentMSecsSinceEpoch() + 60000)}, {"partial", false}, {"agents", 1},
                                         {"models", QJsonArray{QJsonObject{{"model_id", r.path.section('/', 2, 2)}, {"tokens", 5}}}}}).toJson();
        return true;
    };
    Backend b(host.url());
    const auto chat = [](const char *id, const char *parent) { return QVariantMap{{"id", id}, {"parent_id", parent}, {"project_id", ""}, {"status", "running"}}; };
    b.m_threads = {{"t1", chat("t1", "")}, {"t2", chat("t2", "t1")}, {"t3", chat("t3", "t2")}, {"o1", chat("o1", "")}};
    b.m_chatUsageEvery = 400;
    const auto reads = [&](const QString &id) { return host.count("GET", "/threads/" + id + "/usage/summary"); };
    const auto event = [&](const char *type, const char *tid) { b.handleEvent({{"type", type}, {"thread_id", tid}, {"payload", QVariantMap{}}}); };
    b.selectThread("t1");
    b.watchChatUsage(true); // an older server: never asked
    event("chat_stats", "t1");
    QTest::qWait(150);
    QCOMPARE(reads("t1"), 0);
    b.watchChatUsage(false);
    b.m_server = {{"chat_usage", true}};
    event("chat_stats", "t1"); // the panel is closed
    QTest::qWait(150);
    QCOMPARE(reads("t1"), 0);
    b.watchChatUsage(true);
    QTRY_COMPARE(b.chatUsage().value("agents").toInt(), 1);
    QCOMPARE(reads("t1"), 1);
    QVERIFY(qAbs(b.chatUsage().value("skew").toDouble() - 60000) < 5000);
    for (int i = 0; i < 5; ++i) { // a burst, of the chat and of an agent's consult: one more read, once it's due
        event("chat_stats", "t1");
        event("run_finished", "t3");
    }
    QCOMPARE(reads("t1"), 1);
    QTRY_COMPARE(reads("t1"), 2);
    QTest::qWait(500);
    event("chat_stats", "o1"); // another chat's work
    QTest::qWait(150);
    QCOMPARE(reads("t1"), 2);
    event("chat_stats", "t3");
    QTRY_COMPARE(reads("t1"), 3);
    QTest::qWait(500);
    b.resync(); // back online: what happened meanwhile isn't replayed
    QTRY_COMPARE(reads("t1"), 4);
    b.selectThread("o1"); // at once, and never the other chat's figures
    QVERIFY(b.chatUsage().isEmpty());
    QTRY_COMPARE(b.chatUsage().value("models").toList().value(0).toMap().value("model_id").toString(), QString("o1"));
    event("chat_stats", "o1");
    b.watchChatUsage(false); // closed before the next read was due
    QTest::qWait(600);
    QCOMPARE(reads("o1"), 1);
    b.m_server = {{"version", "old"}};
    b.watchChatUsage(true);
    b.loadServer(); // updated with the panel open
    QTRY_COMPARE(reads("o1"), 2);
}
