#include "switchboard_tests.h"

// Settings → Models: the advisor shown is the one saved, also after the list of models
// changes (a new list would otherwise show "None", which Use would then save).
void SwitchboardTests::advisorDefaultSurvivesNewModels() {
    QmlHarness h(900, 900);
    h.backend.m_models = {QVariantMap{{"id", "pv/a"}, {"name", "a"}, {"provider_id", "pv"}, {"caps", QVariantMap{}}},
                          QVariantMap{{"id", "pv/b"}, {"name", "b"}, {"provider_id", "pv"}, {"caps", QVariantMap{}}}};
    QVERIFY2(h.load("import QtQuick\nItem { width: 900; height: 900; ModelsPane { objectName: \"mp\"; width: 860 } }"), qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    QVERIFY(mp);
    mp->setProperty("advisor", "pv/b");
    QObject *sel = h.find("advisorDefault");
    QVERIFY(sel);
    QCOMPARE(sel->property("value").toString(), QString("pv/b"));
    h.backend.m_models.append(QVariantMap{{"id", "pv/c"}, {"name", "c"}, {"provider_id", "pv"}, {"caps", QVariantMap{}}});
    emit h.backend.modelsChanged();
    QCoreApplication::processEvents();
    QCOMPARE(sel->property("displayText").toString(), QString("b")); // still b, not "None"
    // one picked and not saved yet stays too (None is a pick), until another is saved
    QMetaObject::invokeMethod(sel, "picked", Q_ARG(QString, ""));
    QCOMPARE(sel->property("displayText").toString(), QString("None"));
    QMetaObject::invokeMethod(sel, "picked", Q_ARG(QString, "pv/a"));
    h.backend.m_models.prepend(QVariantMap{{"id", "pv/d"}, {"name", "d"}, {"provider_id", "pv"}, {"caps", QVariantMap{}}});
    emit h.backend.modelsChanged();
    QCoreApplication::processEvents();
    QCOMPARE(sel->property("displayText").toString(), QString("a"));
    mp->setProperty("advisor", "pv/c");
    QCOMPARE(sel->property("displayText").toString(), QString("c"));
}

// Settings → Models: the providers open collapsed (a count, no models), a click on the
// chevron shows one's models, and it stays open when the list reloads (a test, a refresh).
void SwitchboardTests::providersOpenCollapsed() {
    // (made before the view: they outlive it, so its bindings never read them as null at the end)
    HostSetup hostSetup;
    Clipboard clipboard;
    QmlHarness h(1280, 860);
    h.backend.m_providers = {QVariantMap{{"id", "pv_i"}, {"name", "Inkling 2 Mini"}, {"kind", "openai-compatible"}, {"base_url", "http://inkling.example.ts.net:8000/v1"}, {"has_key", false}},
                             QVariantMap{{"id", "pv_a"}, {"name", "Anthropic"}, {"kind", "anthropic"}, {"base_url", ""}, {"has_key", true}},
                             QVariantMap{{"id", "pv_o"}, {"name", "OpenAI"}, {"kind", "openai"}, {"base_url", ""}, {"has_key", true}}};
    QVariantList models{QVariantMap{{"id", "pv_i/inkling-2-mini"}, {"name", "inkling-2-mini"}, {"provider_id", "pv_i"}, {"tested", true},
                                    {"caps", QVariantMap{{"tools", true}, {"vision", false}, {"context", 131072}}}}};
    for (const char *n : {"claude-fable-5", "claude-fable-5-1", "claude-fable-5-2", "claude-haiku-4-5", "claude-haiku-5-5", "claude-opus-4-6",
                          "claude-opus-5", "claude-opus-5-5", "claude-sonnet-4-5", "claude-sonnet-5"})
        models << QVariantMap{{"id", QString("pv_a/") + n}, {"name", n}, {"provider_id", "pv_a"}, {"tested", QString(n).contains("opus")},
                              {"caps", QVariantMap{{"tools", true}, {"vision", true}, {"reasoning", true}, {"context", 200000}}}};
    for (const char *n : {"gpt-5", "gpt-5-mini", "o4"})
        models << QVariantMap{{"id", QString("pv_o/") + n}, {"name", n}, {"provider_id", "pv_o"}, {"caps", QVariantMap{{"tools", true}, {"context", 400000}}}};
    h.backend.m_models = models;
    h.backend.m_modelsLoaded = true;
    h.view.rootContext()->setContextProperty("hostSetup", &hostSetup);
    h.view.rootContext()->setContextProperty("clipboard", &clipboard);
    QVERIFY2(h.load("import QtQuick\nimport QtQuick.Controls.Material\nRectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent;"
                    " Material.background: Ui.raised; Material.foreground: Ui.strong; Settings { objectName: \"settings\"; anchors.fill: parent; onShowRequested: visible = true; onLeaveRequested: visible = false } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *settings = h.find("settings");
    QVERIFY(settings);
    QMetaObject::invokeMethod(settings, "openTab", Q_ARG(QVariant, 0)); // Settings → Models
    QTest::qWait(300);
    QObject *mp = nullptr;
    for (QObject *o : h.view.rootObject()->findChildren<QObject *>())
        if (o->property("priceFor").isValid()) mp = o;
    QVERIFY(mp);
    QTRY_VERIFY(mp->property("active").toBool()); // (once the popup has opened)
    // collapsed: every provider with its count, none of their models
    QString t = h.texts();
    QVERIFY(t.contains("Inkling 2 Mini") && t.contains("Anthropic") && t.contains("OpenAI"));
    QVERIFY(t.contains("10 models") && t.contains("1 model") && t.contains("3 models"));
    QVERIFY(!t.contains("claude-fable-5") && !t.contains("gpt-5") && !t.contains("inkling-2-mini"));
    h.shot("models-collapsed");
    // a click on Anthropic's chevron shows its models, only its
    const QList<QQuickItem *> chevrons = itemsNamed(h.view.contentItem(), "providerDisclose");
    QCOMPARE(chevrons.size(), 3);
    QQuickItem *anthropic = chevrons[1];
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, anthropic->mapToScene(QPointF(10, anthropic->height() / 2)).toPoint());
    QTRY_VERIFY(h.texts().contains("claude-fable-5-2"));
    t = h.texts();
    // tested ones show when, untested ones a Test button; older versions fold
    QVERIFY(t.contains("claude-opus-5-5") && t.contains("Test") && !t.contains("Re-test"));
    QVERIFY(t.contains("6 older models") && !t.contains("claude-opus-4-6") && !t.contains("claude-haiku-4-5"));
    QVERIFY(t.contains("tools, vision, reasoning, 200k on all"));
    QVERIFY(!t.contains("gpt-5") && !t.contains("inkling-2-mini"));
    h.shot("models-expanded");
    // a click unfolds the older ones, and again folds them
    auto older = [&] { for (QQuickItem *o : itemsNamed(h.view.contentItem(), "olderModels")) if (o->isVisible()) return o; return (QQuickItem *)nullptr; };
    QVERIFY(older());
    h.click(older());
    QTRY_VERIFY(h.texts().contains("claude-opus-4-6") && h.texts().contains("Hide older models"));
    h.click(older());
    QTRY_VERIFY(!h.texts().contains("claude-opus-4-6") && h.texts().contains("6 older models"));
    // the list reloads (as after a test): still open
    h.backend.m_providers = QVariantList(h.backend.m_providers);
    h.backend.m_models = QVariantList(models);
    h.backend.m_modelsLoaded = true;
    emit h.backend.modelsChanged();
    QCoreApplication::processEvents();
    QVERIFY(h.texts().contains("claude-haiku-5-5"));
    // a click again hides them; opening the page again starts collapsed
    anthropic = itemsNamed(h.view.contentItem(), "providerDisclose")[1];
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, anthropic->mapToScene(QPointF(10, anthropic->height() / 2)).toPoint());
    QTRY_VERIFY(!h.texts().contains("claude-haiku-5-5"));
    QMetaObject::invokeMethod(mp, "setOpen", Q_ARG(QVariant, "pv_o"), Q_ARG(QVariant, true));
    QVERIFY(h.texts().contains("gpt-5-mini"));
    mp->setProperty("active", false);
    mp->setProperty("active", true);
    QCoreApplication::processEvents();
    QVERIFY(!h.texts().contains("gpt-5-mini"));
    // a model's prices open: its provider shows it
    QMetaObject::invokeMethod(mp, "editPrices", Q_ARG(QVariant, models[0]));
    QCoreApplication::processEvents();
    QVERIFY(h.texts().contains("inkling-2-mini"));
}

// the names the pickers show: the same cases as Android's ModelNamesTest
void SwitchboardTests::modelNames_data() {
    QTest::addColumn<QString>("id");
    QTest::addColumn<QString>("label");
    QTest::addColumn<QString>("own");
    QTest::addColumn<QString>("name");
    QTest::newRow("claude id") << "claude-opus-5-6" << "" << "" << "Opus 5.6";
    QTest::newRow("dated") << "claude-haiku-5-5-20260901" << "Claude Haiku 5.5" << "" << "Haiku 5.5";
    QTest::newRow("old order") << "claude-3-5-sonnet-20241022" << "Claude Sonnet 3.5 (Old)" << "" << "Sonnet 3.5";
    QTest::newRow("no minor") << "claude-opus-4-20250514" << "" << "" << "Opus 4";
    QTest::newRow("path, dot") << "anthropic/claude-opus-5.6" << "Anthropic: Claude Opus 5.6" << "" << "Opus 5.6";
    QTest::newRow("a variant") << "anthropic/claude-opus-5.6:batch" << "Anthropic: Claude Opus 5.6 (batch)" << "" << "Opus 5.6 (batch)";
    QTest::newRow("a label") << "openai/gpt-5.5-codex" << "OpenAI: GPT-5.5 Codex" << "" << "GPT-5.5 Codex";
    QTest::newRow("no label") << "Qwen/Qwen4-35B-A3B" << "" << "" << "Qwen4-35B-A3B";
    QTest::newRow("the user's") << "claude-opus-5-6" << "Claude Opus 5.6" << "Claude big: mine" << "Claude big: mine";
}

void SwitchboardTests::modelNames() {
    QFETCH(QString, id);
    QFETCH(QString, label);
    QFETCH(QString, own);
    QTEST(ModelNames::shortName({{"name", id}, {"caps", QVariantMap{{"label", label}, {"label_user", own}}}}), "name");
}

// where an id must never show: a model's name, else its id in words, and never its account's id
void SwitchboardTests::modelsReadWithoutIds() {
    Backend b("http://127.0.0.1:1");
    b.m_providers = {QVariantMap{{"id", "pv_408b73b73f"}, {"name", "Anthropic"}, {"kind", "anthropic"}}, QVariantMap{{"id", "pv_own"}, {"name", "Self Hosted"}, {"kind", "openai-compatible"}}};
    auto model = [](const QString &provider, const QString &name, const QVariantMap &caps = {}) {
        return QVariantMap{{"id", provider + "/" + name}, {"name", name}, {"provider_id", provider}, {"caps", caps}};
    };
    b.m_models = {model("pv_408b73b73f", "claude-opus-5-6"), model("pv_408b73b73f", "claude-haiku-5-5-20260901"), model("pv_408b73b73f", "claude-haiku-5-5-20260801"),
                  model("pv_own", "qwen4-35b-a3b"), model("pv_own", "org/other", {{"label_user", "fast-one"}})};
    const QList<QPair<QString, QString>> cases{
        {"pv_408b73b73f/claude-opus-5-6", "Anthropic · Opus 5.6"},
        {"pv_408b73b73f/claude-haiku-5-5-20260901", "Anthropic · Haiku 5.5"}, // (the pickers tell two alike apart by their ids)
        {"pv_own/qwen4-35b-a3b", "Self Hosted · Qwen4 35B A3B"},
        {"pv_own/org/other", "Self Hosted · fast-one"}, // the user's own name, as it is
        {"pv_gone/claude-fable-5-2", "Fable 5.2"},
        {"pv_gone/openai/gpt-5.5-codex", "GPT 5.5 Codex"},
        {"pv_gone/claude-opus-5-6-thinking", "Claude Opus 5.6 Thinking"},
        {"pv_gone/gpt-4.1-2025-04-14", "GPT 4.1"},
        {"pv_gone/gemini-2.5-pro-preview-05-06", "Gemini 2.5 Pro Preview 05 06"},
        {"pv_gone/my_model", "My Model"},
        {"pv_gone", "Unknown model"},
        {"", ""},
    };
    for (const auto &[id, name] : cases)
        QCOMPARE(b.modelFriendly(id), name);
    QCOMPARE(b.withModelNames("No answer from pv_408b73b73f/claude-opus-5-6. Tried pv_0123456789/gpt-5.5-codex, then pv_0123456789: gave up"),
             QString("No answer from Anthropic · Opus 5.6. Tried GPT 5.5 Codex, then Unknown model: gave up"));
    const QList<QPair<QString, QString>> outcomes{ // (as the server sends them: no "_", cut at its limit)
        {"No answer from pv408b73b73f/claude-opus-5-6, so I stopped", "No answer from Anthropic · Opus 5.6, so I stopped"},
        {"No answer from pv0123456789/gpt-5.5-codex.", "No answer from GPT 5.5 Codex."},
        {"No answer from pv0123456789/gpt-5.5-…", "No answer from GPT 5.5…"},
        {"No answer from pv0123456789/…", "No answer from Unknown model…"},
        {"No answer from pv01234…", "No answer from Unknown model…"},
        {"No answer from pv_…", "No answer from Unknown model…"},
        {"Resized pv…, pv1…, the pvc… and pvc", "Resized pv…, pv1…, the pvc… and pvc"},
    };
    for (const auto &[text, named] : outcomes)
        QCOMPARE(b.withModelNames(text), named);
    QCOMPARE(b.withModelNames("storefront #412 sets pv_size"), QString("storefront #412 sets pv_size"));
}

// when the account shows, what folds, what a search finds and in which order
void SwitchboardTests::modelRows() {
    auto model = [](const QString &provider, const QString &name, const QString &own = QString(), int context = 0) {
        return QVariantMap{{"id", provider + "/" + name}, {"name", name}, {"provider_id", provider}, {"caps", QVariantMap{{"label_user", own}, {"context", context}}}};
    };
    const QVariantList providers{QVariantMap{{"id", "max"}, {"name", "Personal"}, {"kind", "claude-subscription"}},
                                 QVariantMap{{"id", "api"}, {"name", "Work"}, {"kind", "anthropic"}},
                                 QVariantMap{{"id", "own"}, {"name", "Self Hosted"}, {"kind", "openai-compatible"}}};
    const QVariantList models{model("max", "claude-fable-5-2"), model("max", "claude-opus-5-6", "", 1000000), model("max", "claude-opus-5-5"), model("max", "claude-opus-4-8"),
                              model("api", "claude-opus-5-6"), model("api", "claude-haiku-5-5-20260901"), model("api", "claude-haiku-5-5-20260801"),
                              model("own", "Qwen4-35B-A3B", "", 262144), model("own", "Other", "Fast one")};
    const auto names = ModelNames::names(models, providers);
    QVERIFY(names.value("max/claude-opus-5-6").shared); // both accounts have it
    QCOMPARE(names.value("api/claude-opus-5-6").account, QString("Work"));
    QVERIFY(!names.value("max/claude-opus-5-5").shared);
    QCOMPARE(names.value("api/claude-haiku-5-5-20260901").name, QString("claude-haiku-5-5-20260901")); // two of one account read the same
    QCOMPARE(names.value("own/Other").name, QString("Fast one"));

    auto ids = [&](const QString &query, const QStringList &keep = {}, const QStringList &unfolded = {}) {
        QStringList out;
        for (const auto &r : ModelNames::rows(models, providers, names, query, keep, unfolded))
            out << (r.toMap().value("type") == "older" ? "+" + r.toMap().value("count").toString() : r.toMap().value("id").toString());
        return out;
    };
    const QStringList rest{"api/claude-opus-5-6", "api/claude-haiku-5-5-20260901", "api/claude-haiku-5-5-20260801", "own/Qwen4-35B-A3B", "own/Other"};
    QCOMPARE(ids(""), QStringList({"max/claude-opus-5-6", "max/claude-fable-5-2", "+2"}) + rest);
    QCOMPARE(ids("", {"max/claude-opus-4-8"}), QStringList({"max/claude-opus-5-6", "max/claude-fable-5-2", "max/claude-opus-4-8", "+1"}) + rest); // the chosen one never folds
    QCOMPARE(ids("", {}, {"max"}), QStringList({"max/claude-opus-5-6", "max/claude-fable-5-2", "+2", "max/claude-opus-5-5", "max/claude-opus-4-8"}) + rest);
    QCOMPARE(ids("opus"), QStringList({"max/claude-opus-5-6", "api/claude-opus-5-6", "max/claude-opus-5-5", "max/claude-opus-4-8"})); // (older ones too)
    QCOMPARE(ids("work OPUS"), QStringList({"api/claude-opus-5-6"}));
    QCOMPARE(ids("opus-5-5"), QStringList({"max/claude-opus-5-5"})); // (as its id has it)
    QCOMPARE(ids("fast"), QStringList({"own/Other"}));
    QCOMPARE(ids("nothing"), QStringList());

    QCOMPARE(ModelNames::contextText(400000), QString("400k"));
    QCOMPARE(ModelNames::contextText(262144), QString("262k"));
    QCOMPARE(ModelNames::contextText(1000000), QString("1M"));
    QCOMPARE(ModelNames::contextText(1048576), QString("1M"));
    QCOMPARE(ModelNames::contextText(1500000), QString("1.5M"));
    QCOMPARE(ModelNames::contextText(0), QString());
}

void SwitchboardTests::olderVersionsFold() {
    auto older = [](const QStringList &names, const QStringList &keep = {}) {
        QVariantList list;
        for (const auto &n : names)
            list << QVariantMap{{"id", n}, {"name", n}};
        QStringList out = ModelNames::olderIds(list, keep).values();
        out.sort();
        return out;
    };
    const QStringList mixed{"claude-opus-4-5", "claude-opus-4-1", "claude-sonnet-4-20250514", "claude-sonnet-4-5", "gpt-5", "gpt-5-mini", "gpt-4.1", "qwen"};
    QCOMPARE(older(mixed), QStringList({"claude-opus-4-1", "claude-sonnet-4-20250514", "gpt-4.1"}));
    QCOMPARE(older(mixed, {"claude-opus-4-1", "gpt-4.1"}), QStringList({"claude-sonnet-4-20250514"}));
    // a date or a stamp is no version: it never beats a newer one
    QCOMPARE(older({"gpt-5-2025-08-07", "gpt-5", "gpt-5.1", "gpt-5.2", "gpt-5.2-2025-12-11"}), QStringList({"gpt-5", "gpt-5-2025-08-07", "gpt-5.1"}));
    QCOMPARE(older({"kimi-k2-0905", "kimi-k2.5"}), QStringList({"kimi-k2-0905"}));
    QCOMPARE(older({"mistral-large-2411", "mistral-large-2512"}), QStringList({"mistral-large-2411"}));
    QCOMPARE(older({"gpt-4", "gpt-4-0613", "gpt-4-0314"}), QStringList({"gpt-4-0314"}));
}

// a setting's model field: short names, a search, a fold that isn't a choice, and what a
// narrow field gives up first
void SwitchboardTests::modelSelectField() {
    AppHarness h("http://127.0.0.1:9", "dark", 700, 640);
    QVariantList models;
    for (const QString &p : {QString("max"), QString("work")})
        for (const char *n : {"claude-fable-5-2", "claude-opus-5-6", "claude-opus-4-8"})
            models << QVariantMap{{"id", p + "/" + n}, {"provider_id", p}, {"name", n}, {"caps", QVariantMap{{"context", 1000000}}}};
    h.backend.m_models = models;
    h.backend.m_providers = {QVariantMap{{"id", "max"}, {"name", "Personal"}, {"kind", "claude-subscription"}}, QVariantMap{{"id", "work"}, {"name", "Anthropic Work"}, {"kind", "anthropic"}}};
    h.backend.m_modelsLoaded = true;
    QVERIFY2(h.load("Item { ModelSelect { property string got: \"-\"; objectName: \"sel\"; x: 20; y: 20; width: 300; models: backend.models; choices: [{ id: \"\", name: \"None\" }]; value: \"max/claude-opus-5-6\"; onPicked: (id) => { got = id; value = id } } }"), qPrintable(h.warnings.join("\n")));
    QObject *sel = h.find("sel");
    auto got = [&] { return sel->property("got").toString(); };
    QCOMPARE(sel->property("displayText").toString(), QString("Opus 5.6 · Personal"));

    auto open = [&] { QMetaObject::invokeMethod(sel, "clicked"); QTRY_VERIFY(h.showing("modelSearch") != nullptr); QTRY_VERIFY(h.showing("modelSearch")->hasActiveFocus()); };
    open();
    QTRY_COMPARE(h.showing("modelCount")->property("text").toString(), QString("6"));
    QTRY_VERIFY(h.texts().contains("1 older model"));
    // Enter on the fold opens it and picks nothing
    h.key(Qt::Key_Down);
    h.key(Qt::Key_Down);
    h.key(Qt::Key_Return);
    QTRY_VERIFY(h.texts().contains("Hide older models"));
    QVERIFY(h.showing("modelSearch"));
    QCOMPARE(got(), QString("-"));
    // a search picks by name and account
    h.type("fable work");
    QTRY_COMPARE(h.showing("modelCount")->property("text").toString(), QString("1 of 6"));
    h.key(Qt::Key_Return);
    QCOMPARE(got(), QString("work/claude-fable-5-2"));
    QTRY_VERIFY(!h.showing("modelSearch"));
    QCOMPARE(sel->property("displayText").toString(), QString("Fable 5.2 · Anthropic Work"));
    // the setting's own choice; Esc changes nothing
    open();
    h.type("none");
    h.key(Qt::Key_Return);
    QCOMPARE(got(), QString(""));
    QTRY_VERIFY(!h.showing("modelSearch"));
    open();
    h.key(Qt::Key_Down);
    h.key(Qt::Key_Escape);
    QTRY_VERIFY(!h.showing("modelSearch"));
    QCOMPARE(got(), QString(""));
    // a model the server lost says so
    sel->setProperty("value", "max/claude-opus-6");
    QCOMPARE(sel->property("displayText").toString(), QString("Opus 6 · not available"));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// models that change under an open list move neither the highlight, the search's either, nor the
// list; and the model a field shows can be picked (it may only stand in for none)
void SwitchboardTests::modelListKeepsItsPlace() {
    AppHarness h("http://127.0.0.1:9", "dark", 700, 640);
    QVariantList models;
    for (int i = 0; i < 80; ++i)
        models << QVariantMap{{"id", QString("own/m%1").arg(i)}, {"provider_id", "own"}, {"name", QString("alpha%1x").arg(i)}, {"caps", QVariantMap{}}};
    h.backend.m_models = models;
    h.backend.m_providers = {QVariantMap{{"id", "own"}, {"name", "Box"}, {"kind", "openai-compatible"}}};
    h.backend.m_modelsLoaded = true;
    QVERIFY2(h.load("Item { ModelSelect { property string got: \"-\"; objectName: \"sel\"; x: 20; y: 20; width: 300; models: backend.models; value: \"own/m0\"; onPicked: (id) => got = id } }"), qPrintable(h.warnings.join("\n")));
    QObject *sel = h.find("sel");
    auto open = [&] { QMetaObject::invokeMethod(sel, "clicked"); QTRY_VERIFY(h.showing("modelSearch") != nullptr); QTRY_VERIFY(h.showing("modelSearch")->hasActiveFocus()); };
    auto reload = [&](const QString &name) {
        models.prepend(QVariantMap{{"id", "own/" + name}, {"provider_id", "own"}, {"name", name}, {"caps", QVariantMap{}}});
        h.backend.m_models = models;
        emit h.backend.modelsChanged();
    };
    open();
    h.key(Qt::Key_Return);
    QCOMPARE(sel->property("got").toString(), QString("own/m0"));
    QTRY_VERIFY(!h.showing("modelSearch"));

    open();
    h.type("alpha");
    h.key(Qt::Key_Down);
    h.key(Qt::Key_Down);
    reload("alphanew");
    QTRY_COMPARE(h.showing("modelCount")->property("text").toString(), QString("81 of 81"));
    h.key(Qt::Key_Return);
    QCOMPARE(sel->property("got").toString(), QString("own/m2"));
    QTRY_VERIFY(!h.showing("modelSearch"));

    open();
    QQuickItem *list = h.showing("modelList");
    QVERIFY(list);
    auto top = [&] { // the row under the search field, and where
        QQuickItem *row = nullptr;
        const qreal y = list->property("contentY").toReal();
        QMetaObject::invokeMethod(list, "itemAt", Q_RETURN_ARG(QQuickItem *, row), Q_ARG(qreal, 20), Q_ARG(qreal, y + 40));
        return row ? QString("%1 %2").arg(row->property("modelData").toMap().value("id").toString()).arg(qRound(row->y() - y)) : QString();
    };
    list->setProperty("contentY", 900);
    const QString was = top();
    QVERIFY2(was.startsWith("own/m2"), qPrintable(was));
    reload("alphanewer");
    QTRY_COMPARE(h.showing("modelCount")->property("text").toString(), QString("82"));
    QCOMPARE(top(), was);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

void SwitchboardTests::modelTextGivesUpTheAccountFirst() {
    AppHarness h("http://127.0.0.1:9", "dark", 700, 200);
    QVERIFY2(h.load("Item { ModelText { objectName: \"mt\"; nameObject: \"n\"; width: 400; name: \"Opus 5.6\"; account: \"Claude Work Subscription\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *mt = h.find("mt");
    QVERIFY(!mt->property("cut").toBool());
    mt->setProperty("width", 150);
    QVERIFY(h.showing("nAccount")->property("truncated").toBool());
    QVERIFY(!h.showing("n")->property("truncated").toBool());
    mt->setProperty("width", 80);
    QVERIFY(!h.showing("nAccount"));
    QVERIFY(!h.showing("n")->property("truncated").toBool());
    QVERIFY(mt->property("cut").toBool());
    // a choice's note drops the account before it's cut: "Server default · Opus 5.6"
    mt->setProperty("name", "Default");
    mt->setProperty("account", "Opus 5.6 · Claude Work Subscription");
    mt->setProperty("width", 160);
    QCOMPARE(h.showing("nAccount")->property("text").toString(), QString("Opus 5.6"));
    QVERIFY(!h.showing("nAccount")->property("truncated").toBool());
}

// The model picker shows an effort row for the highlighted model only when it has levels;
// ← and → choose one (else they move in the filter); Enter sends the model and the level
// in one PATCH, or the level alone for the chat's own model. The chat's model chip says
// the effort in effect: its own, else the project's default when the model has it.
void SwitchboardTests::effortInModelPicker() {
    MockGitHost host;
    QList<QJsonObject> patches;
    QJsonObject thread{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"model_id", "pv_w/claude-haiku-5"}, {"effort", ""}};
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "PATCH" && req.path == "/threads/t1") {
            patches << req.body;
            for (const QString &k : req.body.keys())
                thread[k] = req.body[k];
            body = QJsonDocument(thread).toJson();
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 1000, 760);
    stubMentionModels(h.backend);
    h.backend.m_threads.insert("t1", thread.toVariantMap());
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_project = {{"id", "p"}, {"name", "Demo"}};
    h.backend.m_projectId = "p";
    h.backend.m_threadId = "t1";
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent; onPickModel: mp.open() } ModelPicker { id: mp; objectName: \"mp\" } }"), qPrintable(h.warnings.join("\n")));
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    QObject *mp = h.find("mp");
    // the model chip: the model's name, and the effort merged in beside it (when the model
    // has levels and the header is at its roomy form)
    auto chip = [&] {
        QQuickItem *e = h.showing("modelEffortText");
        QQuickItem *account = h.showing("modelChipTextAccount");
        return h.showing("modelChipText")->property("text").toString() + (account ? " · " + account->property("text").toString() : QString()) + (e ? " · " + e->property("text").toString().toLower() : QString());
    };
    auto effortShown = [&] { return h.showing("effortRow") != nullptr; };
    QCOMPARE(chip(), QString("Haiku 5"));

    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QCOMPARE(mp->property("highlightedId").toString(), QString("pv_w/claude-haiku-5"));
    QVERIFY(!effortShown()); // haiku has no levels
    h.key(Qt::Key_Up); // Opus (Work): it has
    QCOMPARE(mp->property("highlightedId").toString(), QString("pv_w/claude-opus-5-5"));
    QTRY_VERIFY(effortShown());
    QCOMPARE(mp->property("effort").toString(), QString());
    h.key(Qt::Key_Right);
    h.key(Qt::Key_Right);
    h.key(Qt::Key_Right);
    QCOMPARE(mp->property("effort").toString(), QString("high"));
    h.key(Qt::Key_Right);
    h.key(Qt::Key_Left);
    QCOMPARE(mp->property("effort").toString(), QString("high"));
    h.shot("model-picker-effort");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(patches.size(), 1);
    QCOMPARE(QJsonDocument(patches[0]).toJson(QJsonDocument::Compact), QByteArray(R"({"effort":"high","model_id":"pv_w/claude-opus-5-5"})"));
    QTRY_COMPARE(chip(), QString("Opus 5.5 · Work · high"));

    // the chat's own model: only the level changes
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QCOMPARE(mp->property("effort").toString(), QString("high")); // (starts at the chat's)
    h.key(Qt::Key_Left);
    h.key(Qt::Key_Return);
    QTRY_COMPARE(patches.size(), 2);
    QCOMPARE(QJsonDocument(patches[1]).toJson(QJsonDocument::Compact), QByteArray(R"({"effort":"medium"})"));
    QTRY_COMPARE(chip(), QString("Opus 5.5 · Work · medium"));

    // the chip is the way in (the effort merged with the model): a click opens the picker,
    // which starts at the chat's level; the picker's Default clears it
    QTRY_VERIFY(!mp->property("visible").toBool()); // (the picker's closed: a click reaches the header)
    h.click(h.showing("modelChip"));
    QTRY_VERIFY(mp->property("opened").toBool());
    QCOMPARE(mp->property("effort").toString(), QString("medium")); // (it starts at the chat's)
    QMetaObject::invokeMethod(mp, "close");
    QTRY_VERIFY(!mp->property("visible").toBool());
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    for (int i = 0; i < 3; ++i) // (from medium: high, extra high, max)
        h.key(Qt::Key_Right);
    QCOMPARE(mp->property("effort").toString(), QString("max"));
    h.shot("model-picker-effort-max");
    h.key(Qt::Key_Return);
    QTRY_COMPARE(patches.size(), 3);
    QCOMPARE(QJsonDocument(patches[2]).toJson(QJsonDocument::Compact), QByteArray(R"({"effort":"max"})"));
    QTRY_COMPARE(chip(), QString("Opus 5.5 · Work · max"));
    // and back to Default: the chat's own level goes (no project default yet: the chip says Default)
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    for (int i = 0; i < 6; ++i) // (left reaches the first key, Default, and stays)
        h.key(Qt::Key_Left);
    QCOMPARE(mp->property("effort").toString(), QString(""));
    h.key(Qt::Key_Return);
    QTRY_COMPARE(patches.size(), 4);
    QCOMPARE(QJsonDocument(patches[3]).toJson(QJsonDocument::Compact), QByteArray(R"({"effort":""})"));
    QTRY_COMPARE(chip(), QString("Opus 5.5 · Work · default"));

    // a model without levels: ← and → move in the filter
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    h.type("sonnet");
    QTRY_COMPARE(mp->property("highlightedId").toString(), QString("pv_p/claude-sonnet-5"));
    QVERIFY(!effortShown());
    QObject *filter = h.showing("modelSearch");
    QVERIFY(filter);
    const int at = filter->property("cursorPosition").toInt();
    h.key(Qt::Key_Left);
    QCOMPARE(filter->property("cursorPosition").toInt(), at - 1);
    QMetaObject::invokeMethod(mp, "close");

    // a filter typed for a model with levels: ← moves in it, Alt+→ changes the level
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    h.type("opus-5-5");
    QTRY_COMPARE(mp->property("targetId").toString(), QString("pv_w/claude-opus-5-5"));
    QVERIFY(effortShown());
    filter = h.showing("modelSearch");
    const QString was = mp->property("effort").toString();
    const int end = filter->property("cursorPosition").toInt();
    h.key(Qt::Key_Left);
    QCOMPARE(filter->property("cursorPosition").toInt(), end - 1);
    QCOMPARE(mp->property("effort").toString(), was);
    h.key(Qt::Key_Right, Qt::AltModifier); // (from Default: the lowest, so up)
    QVERIFY(mp->property("effort").toString() != was);
    QMetaObject::invokeMethod(mp, "close");

    // no level of its own: the project's default, when the model has it
    h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"model_id", "pv_w/claude-opus-5-5"}, {"effort", ""}});
    h.backend.m_project.insert("default_effort", "max");
    emit h.backend.projectChanged();
    emit h.backend.threadChanged();
    QTRY_COMPARE(chip(), QString("Opus 5.5 · Work · max"));
    h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"model_id", "pv_w/claude-haiku-5"}, {"effort", ""}});
    emit h.backend.threadChanged();
    QTRY_COMPARE(chip(), QString("Haiku 5")); // (haiku hasn't that level)
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The open project is read again after the stream comes back: a server updated meanwhile may
// hold it in a newer shape (level 3 moves its advisor into its stages), with no event for it.
void SwitchboardTests::openProjectReloadsAfterReconnect() {
    MockGitHost host;
    host.custom = [](const MockGitHost::Req &r, int &, QByteArray &out) {
        const QByteArray project = R"({"id":"pj","name":"Storefront","advisor":"pv/a","stages":{"advisor":{"model":"pv/a","effort":""}}})";
        if (r.method != "GET" || (r.path != "/projects" && r.path != "/projects/pj"))
            return false;
        out = r.path == "/projects" ? "[" + project + "]" : "{\"project\":" + project + "}";
        return true;
    };
    Backend b(host.url());
    b.m_projectId = "pj";
    b.m_project = QVariantMap{{"id", "pj"}, {"name", "Storefront"}, {"advisor", "pv/a"}}; // (as a level 2 server gave it)
    b.resync();
    QTRY_COMPARE(b.project().value("stages").toMap().value("advisor").toMap().value("model").toString(), QString("pv/a"));
}

// The list of models is read again after the stream comes back (an updated server has new
// ones, and their event isn't replayed); one that came back the same is no change, one that
// failed leaves the copy, and a fresh one asked for while another loads still goes.
void SwitchboardTests::modelsReloadWithoutRefresh() {
    MockGitHost host;
    QByteArray models = R"([{"id":"pv/a","name":"a","provider_id":"pv","caps":{}}])";
    int fail = 0;
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method != "GET" || (req.path != "/models" && req.path != "/providers"))
            return false;
        body = req.path == "/models" ? models : QByteArray(R"([{"id":"pv","name":"P","kind":"openai"}])");
        if (fail)
            status = fail;
        return true;
    };
    Backend b(host.url());
    QSignalSpy changed(&b, &Backend::modelsChanged);
    auto idle = [&] { return !b.m_loads["/models"].busy && !b.m_loads["/providers"].busy; }; // (a load asked for during another shares its answer)
    b.resync();
    QTRY_COMPARE(b.models().size(), 1);
    QTRY_COMPARE(b.providers().size(), 1);
    QCOMPARE(changed.size(), 2);
    b.reloadModels();
    QTRY_COMPARE(host.count("GET", "/models"), 2);
    QTRY_COMPARE(host.count("GET", "/providers"), 2);
    QTRY_VERIFY(idle());
    QCOMPARE(changed.size(), 2);

    models = R"([{"id":"pv/a","name":"a","provider_id":"pv","caps":{}},{"id":"pv/b","name":"b","provider_id":"pv","caps":{}}])";
    b.reloadModels();
    b.reloadModels(true); // (one is under way)
    QTRY_COMPARE(host.count("GET", "/models"), 4);
    QStringList queries;
    for (const MockGitHost::Req &r : host.log)
        if (r.path == "/models")
            queries << r.query;
    QCOMPARE(queries, QStringList({"", "", "", "fresh=1"}));
    QTRY_COMPARE(b.models().size(), 2);
    QTRY_VERIFY(idle());

    fail = 500;
    b.reloadModels();
    QTRY_COMPARE(host.count("GET", "/models"), 5);
    QTRY_VERIFY(idle());
    QCOMPARE(b.models().size(), 2);
    QCOMPARE(b.modelText("pv/b"), QString("b"));
    QCOMPARE(b.modelText("pv/x/c"), QString("c (not available)"));
}

// The other places a model is set: the server's advisor, the embedding model, Operator's and
// housekeeping's stay the choice when the list lacks them, never "None" (which would be saved).
void SwitchboardTests::savedModelsStayChosen() {
    MockGitHost host;
    QList<QJsonObject> puts;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.path == "/operator") {
            body = R"({"settings":{"enabled":true,"model_id":"pv/new"}})";
            return true;
        }
        if (!req.path.endsWith("/memory-tidy"))
            return false;
        if (req.method == "PUT")
            puts << req.body;
        body = R"({"schedule":"weekly","model":"pv/new"})";
        return true;
    };
    AppHarness h(host.url(), "dark", 1100, 900);
    h.backend.m_server = {{"operator", true}};
    h.backend.m_projectId = "pj";
    h.backend.m_providers = {QVariantMap{{"id", "pv"}, {"name", "P"}, {"kind", "openai"}}};
    h.backend.m_models = {QVariantMap{{"id", "pv/a"}, {"name", "a"}, {"provider_id", "pv"}, {"tested", 1}, {"caps", QVariantMap{{"tools", true}}}}};
    h.backend.m_modelsLoaded = true;
    h.backend.m_opSettings = {{"enabled", true}, {"model_id", "pv/new"}};
    QVERIFY2(h.load("Column { ModelsPane { objectName: \"mp\"; width: 860 } OperatorPane { width: 860 } MemoryTidyCard { objectName: \"tidy\"; width: 860 } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    mp->setProperty("advisor", "pv/new");
    mp->setProperty("memSearch", QVariantMap{{"embedding_model", "pv/new"}});
    QMetaObject::invokeMethod(h.find("tidy"), "load");
    for (const char *n : {"advisorDefault", "embeddingModel", "operatorModel", "tidyModel"})
        QTRY_COMPARE_WITH_TIMEOUT(n + h.find(n)->property("displayText").toString(), n + QString("new · not available"), 3000);
    h.backend.m_models.prepend(QVariantMap{{"id", "pv/new"}, {"name", "new"}, {"provider_id", "pv"}, {"tested", 1}, {"caps", QVariantMap{{"tools", true}}}});
    emit h.backend.modelsChanged();
    for (const char *n : {"advisorDefault", "embeddingModel", "operatorModel", "tidyModel"})
        QTRY_COMPARE_WITH_TIMEOUT(n + h.find(n)->property("displayText").toString(), n + QString("new"), 3000);
    // how often it runs, changed: its model stays
    QMetaObject::invokeMethod(h.find("tidySchedule"), "activated", Q_ARG(int, 1));
    QTRY_COMPARE(puts.size(), 1);
    QCOMPARE(puts[0], (QJsonObject{{"schedule", "monthly"}}));
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// Settings → Models → OpenAI → ChatGPT plan: the browser's round trip (once more when the server
// asks), said "connected" only after the exchange; the user's yes, then automations' own; and a
// refusal, a decline and a pasted address.
void SwitchboardTests::chatGptPlan() {
    MockGitHost host;
    QJsonObject plan{{"account", "sam@example.com"}, {"state", "ok"}, {"state_detail", ""}, {"last_limit_at", 0}, {"consent", false}, {"automations", false},
                     {"usage_url", "https://chatgpt.com/settings/usage"}};
    bool there = false;
    QJsonObject answer;
    int answerStatus = 0, signIns = 0;
    auto provider = [&] { return QJsonObject{{"id", "pv_g"}, {"name", "ChatGPT plan"}, {"kind", "chatgpt-plan"}, {"has_key", true}, {"chatgpt_plan", plan}}; };
    auto page = [&] {
        const QString s = "s" + QString::number(++signIns);
        return QJsonObject{{"url", "http://127.0.0.1:4555/auth?state=" + s}, {"state", s}};
    };
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        auto say = [&](const QJsonObject &o) { body = QJsonDocument(o).toJson(); return true; };
        if (req.path == "/whoami") return say({{"version", "1.26.0"}, {"api", 6}, {"api_min", 1}, {"chatgpt_plan", true}});
        if (req.path == "/providers") { body = QJsonDocument(there ? QJsonArray{provider()} : QJsonArray{}).toJson(); return true; }
        if (req.path == "/chatgpt-plan/auth") return say(page());
        if (req.path == "/chatgpt-plan/connect") {
            status = answerStatus;
            if (status == 201) there = true;
            return say(status == 202 ? page() : status == 201 ? QJsonObject{{"provider", provider()}, {"models", QJsonArray{}}} : answer);
        }
        if (req.path == "/chatgpt-plan/consent") {
            if (req.body["use"].toBool()) plan["consent"] = true;
            if (req.body.contains("automations")) plan["automations"] = req.body["automations"];
            return say(provider());
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 900, 900);
    h.backend.m_server = {{"chatgpt_plan", true}};
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " Flickable { anchors.fill: parent; anchors.margins: 20; contentHeight: mp.implicitHeight; ModelsPane { id: mp; objectName: \"mp\"; active: true; width: parent.width } } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    QMetaObject::invokeMethod(mp, "pickKind", Q_ARG(QVariant, "chatgpt-plan"));
    QVERIFY(h.texts().contains("Plus and Pro can share their usage"));
    QVERIFY(!h.showing("addProvider"));
    QNetworkAccessManager net;
    net.setProxy(QNetworkProxy::NoProxy);
    auto last = [&](const QString &path) {
        for (qsizetype i = host.log.size() - 1; i >= 0; --i)
            if (host.log[i].path == path) return host.log[i].body;
        return QJsonObject();
    };
    auto start = [&] { // up to the browser: its page opened, the callback named
        m_opened.clear();
        h.click(h.showing("chatGptContinue"));
        QTRY_COMPARE(h.backend.chatGptStep(), QString("browser"));
        QCOMPARE(m_opened.size(), 1);
        QCOMPARE(m_opened[0], QUrl("http://127.0.0.1:4555/auth?state=s" + QString::number(signIns)));
    };
    auto back = [&](const QString &query) {
        QNetworkRequest r(QUrl(last("/chatgpt-plan/auth")["callback"].toString() + query));
        r.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
        return std::unique_ptr<QNetworkReply>(net.get(r));
    };

    // declined in the browser: nothing to exchange, the server is told
    start();
    auto no = back("?error=access_denied&state=s1");
    QTRY_VERIFY(no->isFinished());
    QVERIFY(no->readAll().contains("Not connected"));
    QTRY_VERIFY(h.texts().contains("You didn't allow Switchboard to use your ChatGPT plan"));
    QTRY_COMPARE(host.count("DELETE", "/chatgpt-plan/auth/s1"), 1);
    QCOMPARE(host.log.last().query, QString("declined=true"));
    QCOMPARE(host.count("POST", "/chatgpt-plan/connect"), 0);
    // not an account that may share its plan: OpenAI's page once more, in the same tab, then why
    start();
    answerStatus = 202;
    auto one = back("?code=c&state=s2&client_id=app_1&iss=https%3A%2F%2Fauth.openai.com");
    QTRY_VERIFY(one->isFinished());
    QCOMPARE(one->header(QNetworkRequest::LocationHeader).toString(), QString("http://127.0.0.1:4555/auth?state=s3"));
    QCOMPARE(last("/chatgpt-plan/connect"), (QJsonObject{{"state", "s2"}, {"code", "c"}, {"client_id", "app_1"}, {"iss", "https://auth.openai.com"}, {"error", QJsonValue::Null}}));
    QCOMPARE(m_opened.size(), 1);
    answerStatus = 409;
    answer = {{"error", "OpenAI didn't allow this account to share its plan. Plus or Pro is needed."}};
    auto two = back("?code=c&state=s3");
    QTRY_VERIFY(two->isFinished());
    QVERIFY(two->readAll().contains("Not connected"));
    QTRY_VERIFY(h.texts().contains("Plus or Pro is needed."));
    h.shot("chatgpt-refused");
    QTRY_COMPARE(host.count("DELETE", "/chatgpt-plan/auth/s3"), 1); // (a server that still holds it lets go)
    QVERIFY(h.showing("chatGptOther")); // (another account may be the one meant)
    QMetaObject::invokeMethod(h.showing("chatGptError"), "dismissed");
    QTRY_VERIFY(!h.showing("chatGptError"));
    // given up on OpenAI's page, which may be stuck on the account before: another one can be used
    start();
    h.click(h.showing("chatGptCancel"));
    QTRY_VERIFY(h.showing("chatGptOther"));
    QVERIFY(!h.showing("chatGptError"));
    h.click(h.showing("chatGptOther"));
    QTRY_COMPARE(h.backend.chatGptStep(), QString("browser"));
    QCOMPARE(last("/chatgpt-plan/auth")["other_account"].toBool(), true);
    h.click(h.showing("chatGptCancel"));
    QTRY_COMPARE(h.backend.chatGptStep(), QString());
    // the address pasted: a wrong one is said, declines nothing and leaves the sign-in waiting
    start();
    h.click(h.showing("chatGptPaste"));
    const qsizetype before = host.log.size();
    for (const auto &[address, why] : {std::pair("http://127.0.0.1:5/callback", "isn't the whole address"), std::pair("http://127.0.0.1:5/callback?code=c&sta", "isn't the whole address"), std::pair("http://127.0.0.1:5/callback?error=access_denied&state=s1", "belongs to another sign-in")}) {
        h.showing("chatGptAddress")->setProperty("text", address);
        h.click(h.showing("chatGptFinish"));
        QTRY_VERIFY(h.showing("chatGptPasteError") && h.showing("chatGptPasteError")->property("text").toString().contains(why));
        QCOMPARE(h.backend.chatGptStep(), QString("browser"));
    }
    h.shot("chatgpt-paste-wrong");
    QCOMPARE(host.log.size(), before);
    // the right one connects, and the browser coming back after it is not a second answer
    answerStatus = 201;
    h.showing("chatGptAddress")->setProperty("text", " http://127.0.0.1:5/callback?code=c&state=s6 ");
    QVERIFY(!h.showing("chatGptPasteError"));
    h.click(h.showing("chatGptFinish"));
    QCOMPARE(h.backend.chatGptStep(), QString("finishing"));
    auto late = back("?code=c&state=s6");
    QTRY_VERIFY(late->isFinished());
    QVERIFY(late->error() != QNetworkReply::NoError);
    QTRY_VERIFY(mp->property("chatGpt").toMap().value("id") == "pv_g");
    QCOMPARE(last("/chatgpt-plan/connect"), (QJsonObject{{"state", "s6"}, {"redirect", "http://127.0.0.1:5/callback?code=c&state=s6"}}));
    QCOMPARE(host.count("POST", "/chatgpt-plan/connect"), 3);
    QCOMPARE(h.backend.chatGptStep(), QString());
    // the user's yes comes first
    QObject *ask = h.find("chatGptConsent");
    QTRY_VERIFY(ask->property("opened").toBool());
    h.shot("chatgpt-consent");
    QCOMPARE(host.count("PUT", "/chatgpt-plan/consent"), 0);
    QVERIFY(QMetaObject::invokeMethod(ask, "accepted", Q_ARG(bool, false)));
    QTRY_VERIFY(!ask->property("visible").toBool());
    QCOMPARE(last("/chatgpt-plan/consent"), (QJsonObject{{"use", true}, {"automations", false}}));
    QTRY_VERIFY(h.showing("chatGptAutomations"));
    QVERIFY(h.texts().contains("sam@example.com") && h.texts().contains("connected"));
    h.click(h.showing("chatGptAutomations"));
    QTRY_VERIFY(plan["automations"].toBool());
    QCOMPARE(last("/chatgpt-plan/consent"), (QJsonObject{{"automations", true}}));
    QTRY_VERIFY(h.showing("chatGptAutomations") && h.showing("chatGptAutomations")->property("checked").toBool());
    h.shot("chatgpt-card");
    // OpenAI ended the sign-in
    plan["state"] = "reconnect";
    plan["state_detail"] = "OpenAI ended this sign-in. Sign in again.";
    h.backend.refresh();
    QTRY_VERIFY(h.texts().contains("OpenAI ended this sign-in."));
    QVERIFY(h.texts().contains("sign in again"));
    h.shot("chatgpt-reconnect");
    start();
    h.click(h.showing("chatGptCancel"));
    QTRY_COMPARE(host.count("DELETE", "/chatgpt-plan/auth/s7"), 1);
    // this device signed out of the server: the sign-in under way ends too
    start();
    h.backend.signOut(QJSValue());
    QCOMPARE(h.backend.chatGptStep(), QString());
    QTRY_COMPARE(host.count("DELETE", "/chatgpt-plan/auth/s8"), 1);
    // a page that isn't OpenAI's is never opened
    m_opened.clear();
    for (const char *bad : {"https://auth.openai.com.example/x", "http://me@127.0.0.1/x"}) {
        h.backend.m_gptAuth = new LoopbackAuth(&h.backend);
        QVERIFY(!h.backend.openChatGptPage({{"url", bad}, {"state", "s"}}));
    }
    QVERIFY(m_opened.isEmpty());
    // its models answer agents only
    h.backend.m_models = {QVariantMap{{"id", "pv_g/gpt-6.2-sol"}, {"provider_id", "pv_g"}, {"name", "gpt-6.2-sol"}, {"caps", QVariantMap{}}}};
    QCOMPARE(h.backend.ownCallModels().size(), 0);
}

// The ChatGPT plan stopped a chat: its row says so with the way on, and the notification that it
// failed, not finished; Settings → Usage shows what is known, and no share or reset time.
void SwitchboardTests::chatGptPlanStops() {
    MockGitHost host;
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    QJsonObject plan{{"provider_id", "pv_g"}, {"name", "ChatGPT plan"}, {"account", "sam@example.com"}, {"state", "limit"}, {"state_detail", ""}, {"last_limit_at", now - 3600000},
                     {"consent", true}, {"automations", false}, {"usage_url", "https://chatgpt.com/settings/usage"}, {"requests", 412}, {"tokens", 9183345}};
    host.custom = [&](const MockGitHost::Req &r, int &, QByteArray &body) {
        if (r.path != "/usage/report") return false;
        body = QJsonDocument(QJsonObject{{"days", 7}, {"bucket", "day"}, {"now", now}, {"buckets", QJsonArray{}}, {"rows", QJsonArray{}}, {"today", QJsonArray{}}, {"plans", QJsonArray{}},
                                         {"previous", QJsonObject{{"complete", false}, {"rows", QJsonArray{}}}}, {"chatgpt_plan", plan}}).toJson();
        return true;
    };
    ChatModel m;
    m.apply(ev(1, "error", {{"message", "Usage limit reached: your plan has no more room."}, {"kind", "plan_limit"}, {"code", "x"}, {"usage_url", "https://chatgpt.com/settings/usage"}}));
    m.apply(ev(2, "error", {{"message", "Sign in with ChatGPT again."}, {"kind", "plan_reconnect"}}));
    m.apply(ev(3, "error", {{"message", "Pick another model for this chat."}, {"kind", "plan_refused"}}));
    QCOMPARE(m.items()[0].kind, QString("error"));
    AppHarness h(host.url(), "dark", 760, 700);
    h.view.rootContext()->setContextProperty("rows", &m);
    h.backend.m_server = {{"usage_report", true}, {"chatgpt_plan", true}};
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Column { x: 20; y: 20; width: parent.width - 40; spacing: 12;"
                    " Repeater { model: rows; MessageDelegate { width: parent.width } }"
                    " UsagePane { objectName: \"pane\"; width: parent.width } } }"), qPrintable(h.warnings.join("\n")));
    QMetaObject::invokeMethod(h.find("pane"), "load");
    QTRY_VERIFY2(h.texts().contains("9.2M"), qPrintable(h.texts()));
    const QString shown = h.texts();
    for (const char *t : {"Usage limit reached", "Send a message to carry on.", "Sign in with ChatGPT again.", "Pick another model for this chat.", "412", "Last hit a limit", "OpenAI doesn't tell apps how much of a plan is used"})
        QVERIFY2(shown.contains(t), qPrintable(QString("no \"%1\" in: %2").arg(t, shown)));
    QVERIFY(!shown.contains("%"));
    h.shot("chatgpt-stops");
    m_opened.clear();
    QList<QQuickItem *> ways;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "planAction"))
        if (i->isVisible()) ways << i;
    QCOMPARE(ways.size(), 2); // (none for the refusal: Settings has no way on)
    h.click(ways[0]);
    QCOMPARE(m_opened, QList<QUrl>{QUrl("https://chatgpt.com/settings/usage")});
    QSignalSpy settings(&h.backend, &Backend::settingsRequested);
    h.click(ways[1]);
    QCOMPARE(settings.count(), 1);
    QCOMPARE(settings[0][0].toInt(), 0);
    // not confirmed: no chat may use it, so it isn't "Working"
    plan["consent"] = false;
    plan["state"] = "ok";
    QMetaObject::invokeMethod(h.find("pane"), "load");
    QTRY_COMPARE(h.showing("chatGptUsageState")->property("text").toString(), QString("Not confirmed"));
    QCOMPARE(h.showing("chatGptUsageAction")->property("text").toString(), QString("Confirm in Models"));
    QSignalSpy models(h.find("pane"), SIGNAL(showModels()));
    h.click(h.showing("chatGptUsageAction"));
    QCOMPARE(models.count(), 1);
    h.shot("chatgpt-usage-unconfirmed");
}

// Settings → Models: every provider can be renamed (a taken name is caught before sending,
// the server's refusal shown under the field); OpenRouter's card has its service tier.
void SwitchboardTests::providerRenameAndTier() {
    MockGitHost host;
    QJsonArray providers{QJsonObject{{"id", "pv_w"}, {"name", "Work"}, {"kind", "anthropic"}, {"has_key", true}, {"service_tier", ""}},
                         QJsonObject{{"id", "pv_p"}, {"name", "Personal"}, {"kind", "anthropic"}, {"has_key", true}, {"service_tier", ""}},
                         QJsonObject{{"id", "pv_o"}, {"name", "OpenRouter"}, {"kind", "openrouter"}, {"has_key", true}, {"service_tier", "flex"}}};
    QList<QPair<QString, QJsonObject>> patches;
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "GET" && req.path == "/providers") {
            body = QJsonDocument(providers).toJson();
            return true;
        }
        if (req.method == "GET" && req.path == "/models") {
            body = QJsonDocument(QJsonArray::fromVariantList(twoAccounts())).toJson();
            return true;
        }
        if (req.method == "PATCH" && req.path.startsWith("/providers/")) {
            patches << qMakePair(req.path, req.body);
            if (req.body["name"].toString() == "Clash") {
                status = 409;
                body = R"({"error":"a connection named Clash already exists"})";
                return true;
            }
            for (int i = 0; i < providers.size(); ++i) {
                QJsonObject p = providers[i].toObject();
                if ("/providers/" + p["id"].toString() != req.path) continue;
                for (const QString &k : req.body.keys()) p[k] = req.body[k];
                providers[i] = p;
                body = QJsonDocument(QJsonObject{{"provider", p}, {"models", QJsonArray()}}).toJson();
            }
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 900, 760);
    h.backend.m_providers = providers.toVariantList();
    h.backend.m_models = twoAccounts();
    h.backend.m_modelsLoaded = true;
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " Flickable { anchors.fill: parent; anchors.margins: 20; contentHeight: mp.implicitHeight; ModelsPane { id: mp; objectName: \"mp\"; width: parent.width } } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    // the service tier: OpenRouter's card only, showing what's saved
    QList<QQuickItem *> tiers;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "serviceTier"))
        if (i->isVisible()) tiers << i;
    QCOMPARE(tiers.size(), 1);
    QCOMPARE(tiers[0]->property("currentIndex").toInt(), 2);
    QCOMPARE(tiers[0]->property("displayText").toString(), QString("Flex"));
    QVERIFY(h.texts().contains("Cheaper, may be slower or refused when busy."));
    // rename: the OpenRouter account's pencil (the last), the editor in place
    QList<QQuickItem *> pencils = itemsNamed(h.view.contentItem(), "renameProvider");
    QCOMPARE(pencils.size(), 3); // every provider
    h.click(pencils.last());
    QTRY_COMPARE(mp->property("renaming").toString(), QString("pv_o"));
    QQuickItem *field = h.showing("providerRenameField");
    QVERIFY(field);
    QCOMPARE(field->property("text").toString(), QString("OpenRouter"));
    field->setProperty("text", "work"); // another's name (case aside): caught here
    QVERIFY(!h.showing("providerRenameSave")->isEnabled());
    QVERIFY(h.texts().contains("Another provider is already called that."));
    field->setProperty("text", "OpenRouter (team)");
    QVERIFY(h.showing("providerRenameSave")->isEnabled());
    h.shot("openrouter-card-tier-rename");
    // the server refuses: its word under the field, which keeps what was typed
    field->setProperty("text", "Clash");
    h.click(h.showing("providerRenameSave"));
    QTRY_COMPARE(patches.size(), 1);
    QCOMPARE(patches[0].first, QString("/providers/pv_o"));
    QTRY_VERIFY(h.showing("providerRenameError"));
    QCOMPARE(h.showing("providerRenameError")->property("text").toString(), QString("a connection named Clash already exists"));
    QCOMPARE(h.showing("providerRenameField")->property("text").toString(), QString("Clash"));
    h.shot("provider-rename-error");
    // accepted: the editor closes, the list shows the new name
    h.showing("providerRenameField")->setProperty("text", "Team router");
    QMetaObject::invokeMethod(mp, "rename", Q_ARG(QVariant, h.backend.m_providers[2]), Q_ARG(QVariant, "Team router"));
    QTRY_COMPARE(patches.size(), 2);
    QCOMPARE(QJsonDocument(patches[1].second).toJson(QJsonDocument::Compact), QByteArray(R"({"name":"Team router"})"));
    QTRY_COMPARE(mp->property("renaming").toString(), QString());
    QTRY_VERIFY(h.texts().contains("Team router"));
    // the tier
    QQuickItem *tier = nullptr;
    QTRY_VERIFY([&] { for (QQuickItem *i : itemsNamed(h.view.contentItem(), "serviceTier")) if (i->isVisible()) tier = i; return tier != nullptr; }());
    QMetaObject::invokeMethod(tier, "activated", Q_ARG(int, 3));
    QTRY_COMPARE(patches.size(), 3);
    QCOMPARE(patches[2].first, QString("/providers/pv_o"));
    QCOMPARE(QJsonDocument(patches[2].second).toJson(QJsonDocument::Compact), QByteArray(R"({"service_tier":"priority"})"));
    // another app changed one: the `provider` event reloads the list
    QTRY_VERIFY(!h.backend.m_loads.value("/providers").busy && !h.backend.m_loads.value("/providers").again); // (the tier's reload done)
    const int asked = host.count("GET", "/providers");
    h.backend.handleEvent({{"id", 0}, {"type", "provider"}, {"payload", providers[0].toObject().toVariantMap()}});
    QTRY_COMPARE(host.count("GET", "/providers"), asked + 1);
    QStringList bad;
    for (const QString &w : h.bad())
        if (!w.contains("/events")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// Settings → Models, a Claude subscription (switchboard-core: docs/site/how-to/claude-
// subscription.md): added as Anthropic's second way in with the setup-token; its card shows
// the token's end (a warning in its last 30 days, an error once past) and replaces it in
// place, through the server's confirmation as every provider change (the token in the held
// body only, sent again unchanged, never in what the confirmation shows); a pasted key of
// the wrong form is said before anything goes out; its models aren't tested nor
// offered for memory search, but are as the advisor (it advises as an agent); a server without the kind says to update.
void SwitchboardTests::claudeSubscriptionProvider() {
    MockGitHost host;
    const qint64 now = QDateTime::currentMSecsSinceEpoch(), day = 86400000;
    QJsonArray providers{QJsonObject{{"id", "pv_s"}, {"name", "Claude plan"}, {"kind", "claude-subscription"}, {"has_key", true},
                                     {"base_url", "https://api.anthropic.com/v1"}, {"key_set", now - 350 * day}, {"expires", now + 15 * day}},
                         QJsonObject{{"id", "pv_a"}, {"name", "Anthropic"}, {"kind", "anthropic"}, {"has_key", true}, {"key_set", now}},
                         QJsonObject{{"id", "pv_x"}, {"name", "Old plan"}, {"kind", "claude-subscription"}, {"has_key", true},
                                     {"key_set", now - 400 * day}, {"expires", now - 35 * day}},
                         QJsonObject{{"id", "pv_o"}, {"name", "Bare plan"}, {"kind", "claude-subscription"}, {"has_key", false}}};
    const QJsonArray models{QJsonObject{{"id", "pv_s/claude-sonnet-5-5"}, {"name", "claude-sonnet-5-5"}, {"provider_id", "pv_s"}, {"tested", 0}, {"caps", QJsonObject{{"context", 200000}, {"tools", true}}}},
                            QJsonObject{{"id", "pv_a/claude-opus-5-5"}, {"name", "claude-opus-5-5"}, {"provider_id", "pv_a"}, {"tested", 1}, {"caps", QJsonObject{{"context", 200000}, {"tools", true}}}}};
    QList<QPair<QString, QByteArray>> sent; // every try of a provider change: what and its exact body
    QList<QJsonObject> confirms;            // what the confirmations were asked for
    bool oldServer = false;                 // a server from before the kind
    QString refuse;                         // what the server says to a confirmed change, if it refuses it
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "GET" && req.path == "/providers") {
            body = QJsonDocument(providers).toJson();
            return true;
        }
        if (req.method == "GET" && req.path == "/models") {
            body = QJsonDocument(models).toJson();
            return true;
        }
        if (req.method == "POST" && req.path == "/auth/confirm") {
            confirms << req.body;
            status = 201;
            body = R"({"confirmation_id":"cf1","token":"sbd_ok","expires_at":1893456000000})";
            return true;
        }
        if ((req.method == "PATCH" || req.method == "POST") && req.path.startsWith("/providers")) {
            sent << qMakePair(req.method + " " + req.path, QJsonDocument(req.body).toJson(QJsonDocument::Compact));
            if (oldServer && req.method == "POST") {
                status = 400;
                // (built, not a raw string: moc's lexer misreads escaped quotes inside one)
                body = QJsonDocument(QJsonObject{{"error", "unknown provider kind \"claude-subscription\""}}).toJson();
                return true;
            }
            if (req.headers.value("X-Switchboard-Confirm") != "sbd_ok") { // (an owner change: confirmed first)
                status = 409;
                body = R"({"error":"confirm_required"})";
                return true;
            }
            if (!refuse.isEmpty()) {
                status = 400;
                body = QJsonDocument(QJsonObject{{"error", refuse}}).toJson();
                return true;
            }
            QJsonObject p = req.method == "PATCH" ? providers[0].toObject() : QJsonObject{{"id", "pv_n"}, {"name", req.body["name"]}, {"kind", req.body["kind"]}, {"has_key", true}};
            if (req.method == "PATCH") {
                p["key_set"] = now;
                p["expires"] = now + 365 * day;
                providers[0] = p;
            } else
                status = 201;
            body = QJsonDocument(QJsonObject{{"provider", p}, {"models", QJsonArray()}}).toJson();
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 900, 1400);
    h.backend.m_providers = providers.toVariantList();
    h.backend.m_models = models.toVariantList();
    h.backend.m_modelsLoaded = true;
    QVERIFY2(h.load("Rectangle { color: Ui.bg; Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                    " Flickable { anchors.fill: parent; anchors.margins: 20; contentHeight: mp.implicitHeight; ModelsPane { id: mp; objectName: \"mp\"; width: parent.width } } }"),
             qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    mp->setProperty("active", true); // (Settings → Models is open)
    auto dateOf = [](qint64 ms) { return QLocale().toString(QDateTime::fromMSecsSinceEpoch(ms).date(), "d MMM yyyy"); };
    QVERIFY2(h.texts().contains("Claude subscription · 1 model · token valid until " + dateOf(now + 15 * day)), qPrintable(h.texts()));
    QVERIFY(h.texts().contains("token ends soon")); // (its last 30 days)
    QVERIFY(h.texts().contains("key set"));         // (the API key's card as before)
    QVERIFY(h.texts().contains("Claude subscription · No models · token expired on " + dateOf(now - 35 * day)));
    QVERIFY(h.texts().contains("token expired"));
    QVERIFY(h.texts().contains("no token"));                                    // (one saved without a token)
    QVERIFY(h.texts().split("\n").contains("Claude subscription · No models")); // (no end known: no date)
    QVERIFY(!h.texts().contains("token set"));
    // its models can advise (as an agent): the advisor's list has every model
    QCOMPARE(h.backend.advisorModels().size(), models.size());
    QObject *adv = h.find("advisorDefault");
    QVERIFY(adv);
    QCOMPARE(asVariant(adv->property("models")).toList().size(), models.size());
    // but not memory search's (Keywords only + the API's model)
    QCOMPARE(h.backend.ownCallModels().size(), 1);
    QCOMPARE(h.backend.ownCallModels()[0].toMap().value("id").toString(), QString("pv_a/claude-opus-5-5"));
    QObject *emb = h.find("embeddingModel");
    QVERIFY(emb);
    QCOMPARE(asVariant(emb->property("models")).toList(), h.backend.ownCallModels());
    // nor tested: the API's model has its Test button, the subscription's none
    QMetaObject::invokeMethod(mp, "setOpen", Q_ARG(QVariant, "pv_s"), Q_ARG(QVariant, true));
    QMetaObject::invokeMethod(mp, "setOpen", Q_ARG(QVariant, "pv_a"), Q_ARG(QVariant, true));
    QTRY_COMPARE(itemsNamed(h.view.contentItem(), "modelMenu").size(), 2);
    int testable = 0;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "modelMenu"))
        for (const QVariant &it : i->property("items").toList())
            testable += it.toMap().value("key").toString() == "test";
    QCOMPARE(testable, 1); // (tested already: Re-test is in its menu)
    h.shot("claude-subscription-card");

    // Replace token, on the subscriptions' cards only
    QList<QQuickItem *> keys;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), "replaceToken"))
        if (i->isVisible()) keys << i;
    QCOMPARE(keys.size(), 3);
    h.click(keys[0]);
    QTRY_COMPARE(mp->property("replacing").toString(), QString("pv_s"));
    QQuickItem *field = h.showing("replaceTokenField");
    QVERIFY(field);
    QVERIFY(!h.showing("replaceTokenSave")->isEnabled());
    // a key that isn't a setup-token is said at once, and never goes out (Enter neither)
    field->setProperty("text", "sk-ant-api03-wrong");
    QTRY_VERIFY(h.showing("replaceTokenError"));
    QVERIFY(h.showing("replaceTokenError")->property("text").toString().contains("starts sk-ant-oat01-"));
    QVERIFY(!h.showing("replaceTokenSave")->isEnabled());
    QMetaObject::invokeMethod(field, "accepted");
    QTest::qWait(200);
    QCOMPARE(sent.size(), 0);
    QCOMPARE(mp->property("replacing").toString(), QString("pv_s")); // (still open)
    // a confirmation given up: the field stays as it was, and nothing more goes out
    h.showing("replaceTokenField")->setProperty("text", "sk-ant-oat01-first");
    QTRY_VERIFY(h.showing("replaceTokenSave")->isEnabled());
    h.click(h.showing("replaceTokenSave"));
    QTRY_VERIFY(h.backend.confirmWaiting());
    QCOMPARE(sent.size(), 1);
    h.backend.cancelConfirmWait();
    QTRY_COMPARE(mp->property("rowBusy").toString(), QString());
    QCOMPARE(mp->property("replacing").toString(), QString("pv_s"));
    QCOMPARE(mp->property("tokenDraft").toString(), QString("sk-ant-oat01-first"));
    QVERIFY(!h.showing("replaceTokenError"));
    // the server refuses it, confirmed: its words, as plain text, under the field kept open
    refuse = "the token `claude setup-token` printed was revoked";
    h.click(h.showing("replaceTokenSave"));
    QTRY_VERIFY(h.backend.confirmWaiting());
    h.backend.confirmWithSecret("the-secret");
    QTRY_VERIFY(h.showing("replaceTokenError"));
    QCOMPARE(h.showing("replaceTokenError")->property("text").toString(), QString("the token claude setup-token printed was revoked"));
    QCOMPARE(sent.size(), 3); // (the cancelled try, this one and its confirmed run)
    QCOMPARE(mp->property("replacing").toString(), QString("pv_s"));
    QCOMPARE(mp->property("tokenDraft").toString(), QString("sk-ant-oat01-first"));
    refuse.clear();
    // what's typed survives the cards' rebuild on a reload
    h.backend.m_providers = providers.toVariantList();
    emit h.backend.modelsChanged();
    QTRY_VERIFY(h.showing("replaceTokenField"));
    QCOMPARE(h.showing("replaceTokenField")->property("text").toString(), QString("sk-ant-oat01-first"));
    QCOMPARE(mp->property("replacing").toString(), QString("pv_s"));
    // a setup-token, copied from a wrapped terminal line: the spaces go
    h.showing("replaceTokenField")->setProperty("text", "  sk-ant-oat01-ne w  ");
    QTRY_VERIFY(h.showing("replaceTokenSave")->isEnabled());
    h.click(h.showing("replaceTokenSave"));
    QTRY_VERIFY(h.backend.confirmWaiting()); // (the server asks for a confirmation)
    QCOMPARE(sent.size(), 4);
    QCOMPARE(sent[3].first, QString("PATCH /providers/pv_s"));
    QCOMPARE(sent[3].second, QByteArray(R"({"api_key":"sk-ant-oat01-new"})"));
    QCOMPARE(h.backend.confirmPurpose(), QString("Replace this Claude subscription's token"));
    QVERIFY(!h.backend.confirmPath().contains("oat01"));
    QCOMPARE(mp->property("rowBusy").toString(), QString("pv_s"));
    confirms.clear();
    h.backend.confirmWithSecret("the-secret");
    QTRY_COMPARE(sent.size(), 5); // (the same request again, confirmed: once)
    QCOMPARE(sent[4], sent[3]);
    QCOMPARE(confirms.size(), 1);
    QVERIFY(!QJsonDocument(confirms[0]).toJson().contains("oat01")); // (the confirmation binds the body by its hash only)
    QCOMPARE(confirms[0]["body_sha256"].toString(), QString::fromLatin1(QCryptographicHash::hash(sent[3].second, QCryptographicHash::Sha256).toHex()));
    QTRY_COMPARE(mp->property("replacing").toString(), QString());
    QCOMPARE(mp->property("tokenDraft").toString(), QString()); // (the token isn't kept)
    QTRY_VERIFY(h.texts().contains("token set")); // (a year again)
    QVERIFY(!h.backend.confirmWaiting());
    QTest::qWait(200);
    QCOMPARE(sent.size(), 5);

    // a typed token doesn't outlive the page
    mp->setProperty("active", true);
    QMetaObject::invokeMethod(mp, "startReplace", Q_ARG(QVariant, providers[0].toVariant()));
    QTRY_VERIFY(h.showing("replaceTokenField"));
    h.showing("replaceTokenField")->setProperty("text", "sk-ant-oat01-draft");
    QTRY_COMPARE(mp->property("tokenDraft").toString(), QString("sk-ant-oat01-draft"));
    mp->setProperty("active", false);
    QCOMPARE(mp->property("replacing").toString(), QString());
    QCOMPARE(mp->property("tokenDraft").toString(), QString());
    mp->setProperty("active", true);
    // a provider removed while its token is being replaced: the editor goes too
    QMetaObject::invokeMethod(mp, "startReplace", Q_ARG(QVariant, providers[2].toVariant()));
    QTRY_COMPARE(mp->property("replacing").toString(), QString("pv_x"));
    providers.removeAt(2);
    h.backend.m_providers = providers.toVariantList();
    emit h.backend.modelsChanged();
    QTRY_COMPARE(mp->property("replacing").toString(), QString());

    // adding one: Anthropic, then Claude subscription
    // a setup-token as a self-hosted server's key: said, and not sent
    QMetaObject::invokeMethod(mp, "pickKind", Q_ARG(QVariant, "openai-compatible"));
    QTRY_VERIFY(h.showing("newProviderKeyOptional"));
    h.showing("newProviderName")->setProperty("text", "Box");
    h.showing("newProviderUrl")->setProperty("text", "http://box:8000/v1");
    QTRY_VERIFY(h.showing("addProvider")->isEnabled());
    h.showing("newProviderKeyOptional")->setProperty("text", "sk-ant-oat01-tok");
    QTRY_VERIFY(h.showing("newProviderKeyProblem"));
    QVERIFY(!h.showing("addProvider")->isEnabled());
    h.showing("newProviderName")->setProperty("text", QString());
    QMetaObject::invokeMethod(mp, "pickKind", Q_ARG(QVariant, "anthropic"));
    QTRY_VERIFY(h.showing("anthropicHow"));
    QVERIFY(!h.showing("newProviderKeyProblem")); // (the switch emptied the key)
    QCOMPARE(h.showing("newProviderKey")->property("placeholderText").toString(), QString("API key"));
    // a setup-token pasted as an API key: said, and not sent
    h.showing("newProviderKey")->setProperty("text", "sk-ant-oat01-tok");
    QTRY_VERIFY(h.showing("newProviderKeyProblem"));
    QVERIFY(h.showing("newProviderKeyProblem")->property("text").toString().contains("Claude setup-token"));
    QVERIFY(!h.showing("addProvider")->isEnabled());
    QMetaObject::invokeMethod(h.showing("anthropicHow"), "picked", Q_ARG(QString, "claude-subscription"));
    QTRY_COMPARE(mp->property("kind").toString(), QString("claude-subscription"));
    QCOMPARE(h.showing("newProviderKey")->property("text").toString(), QString()); // (a key never follows a switch)
    QCOMPARE(h.showing("newProviderKey")->property("placeholderText").toString(), QString("Token from claude setup-token"));
    QCOMPARE(h.showing("newProviderName")->property("text").toString(), QString("Claude subscription"));
    QVERIFY(h.texts().contains("Run claude setup-token in a terminal"));
    // a pasted token doesn't follow a switch to another vendor
    h.showing("newProviderKey")->setProperty("text", "sk-ant-oat01-tok");
    QMetaObject::invokeMethod(mp, "pickKind", Q_ARG(QVariant, "openai"));
    QTRY_COMPARE(mp->property("kind").toString(), QString("openai"));
    QCOMPARE(h.showing("newProviderKey")->property("text").toString(), QString());
    QMetaObject::invokeMethod(mp, "pickKind", Q_ARG(QVariant, "claude-subscription"));
    QTRY_COMPARE(mp->property("kind").toString(), QString("claude-subscription"));
    // an API key as the subscription's token: said, and not sent
    h.showing("newProviderKey")->setProperty("text", "sk-ant-api03-key");
    QTRY_VERIFY(h.showing("newProviderKeyProblem"));
    QVERIFY(h.showing("newProviderKeyProblem")->property("text").toString().contains("starts sk-ant-oat01-"));
    QVERIFY(!h.showing("addProvider")->isEnabled());
    h.showing("newProviderKey")->setProperty("text", "sk-ant-oat01-tok");
    QTRY_VERIFY(!h.showing("newProviderKeyProblem"));
    QVERIFY(h.showing("addProvider")->isEnabled());
    h.shot("claude-subscription-add");
    // a server from before the kind: what to do, not its bare refusal
    oldServer = true;
    mp->setProperty("err", QString());
    h.click(h.showing("addProvider"));
    QTRY_VERIFY(!mp->property("err").toString().isEmpty());
    QCOMPARE(mp->property("err").toString(), QString("This server doesn't offer Claude subscriptions yet: update it, then add it again."));
    QCOMPARE(sent.size(), 6);
    QCOMPARE(h.showing("newProviderKey")->property("text").toString(), QString("sk-ant-oat01-tok")); // (the form stays)
    // one that has it: confirmed, then added
    oldServer = false;
    mp->setProperty("err", QString());
    h.click(h.showing("addProvider"));
    QTRY_VERIFY(h.backend.confirmWaiting());
    QCOMPARE(sent.size(), 7);
    QCOMPARE(sent[6].first, QString("POST /providers"));
    const QJsonObject added = QJsonDocument::fromJson(sent[6].second).object();
    QCOMPARE(added["kind"].toString(), QString("claude-subscription"));
    QCOMPARE(added["api_key"].toString(), QString("sk-ant-oat01-tok"));
    QCOMPARE(added["base_url"].toString(), QString());
    QVERIFY(!h.backend.confirmPurpose().contains("oat01"));
    h.backend.confirmWithSecret("the-secret");
    QTRY_COMPARE(sent.size(), 8);
    QCOMPARE(sent[7], sent[6]);
    QTRY_COMPARE(h.showing("newProviderKey")->property("text").toString(), QString()); // (added: the form empties)
    QCOMPARE(mp->property("err").toString(), QString());
    QStringList bad;
    for (const QString &w : h.bad())
        if (!w.contains("/events")) bad << w;
    QVERIFY2(bad.isEmpty(), qPrintable(bad.join("\n")));
}

// A self-hosted model not tested yet is labelled: in the chat on it (a click tests it),
// in the model picker and in Settings → Models; the `models` event brings the result.
void SwitchboardTests::untestedModelLabels() {
    MockGitHost host;
    const QJsonObject qwen{{"id", "pv_q/qwen"}, {"name", "qwen"}, {"provider_id", "pv_q"}, {"tested", 0}, {"untested", true},
                           {"caps", QJsonObject{{"context", 262000}}}};
    QJsonObject tested = qwen;
    tested.remove("untested");
    tested["tested"] = 1764800000;
    tested["caps"] = QJsonObject{{"context", 262000}, {"tools", true}, {"vision", true}, {"reasoning", true}, {"note", "tool calls 3/3; vision ok"}};
    bool done = false;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "GET" && req.path == "/models") {
            body = QJsonDocument(QJsonArray{done ? tested : qwen}).toJson();
            return true;
        }
        if (req.method == "GET" && req.path == "/providers") {
            body = R"([{"id":"pv_q","name":"Qwen box","kind":"openai-compatible","base_url":"http://gpu:8000/v1"}])";
            return true;
        }
        if (req.method == "POST" && req.path == "/models/test") {
            done = true;
            body = QJsonDocument(tested).toJson();
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 1000, 760);
    h.backend.m_providers = {QVariantMap{{"id", "pv_q"}, {"name", "Qwen box"}, {"kind", "openai-compatible"}, {"base_url", "http://gpu:8000/v1"}}};
    h.backend.m_models = {qwen.toVariantMap()};
    h.backend.m_modelsLoaded = true;
    h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"model_id", "pv_q/qwen"}});
    h.backend.m_projects = {QVariantMap{{"id", "p"}, {"name", "Demo"}}};
    h.backend.m_project = {{"id", "p"}, {"name", "Demo"}};
    h.backend.m_projectId = "p";
    h.backend.m_threadId = "t1";
    QVERIFY2(h.load("Item { ChatPane { objectName: \"pane\"; anchors.fill: parent } ModelPicker { objectName: \"mp\" } }"), qPrintable(h.warnings.join("\n")));
    emit h.backend.threadSelected();
    emit h.backend.threadChanged();
    QQuickItem *chip = h.showing("chatUntestedChip");
    QVERIFY(chip);
    QCOMPARE(chip->property("text").toString(), QString("model untested"));
    h.shot("chat-model-untested");
    QObject *mp = h.find("mp");
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QVERIFY(h.texts().contains("untested"));
    h.shot("model-picker-untested");
    QMetaObject::invokeMethod(mp, "close");
    // a click tests it; the chip says so until the result is in
    QTRY_VERIFY(!mp->property("visible").toBool()); // (its closing transition takes clicks)
    h.click(chip);
    QTRY_COMPARE(host.count("POST", "/models/test"), 1);
    QTRY_VERIFY(!h.showing("chatUntestedChip"));
    // the server's `models` event (a background test): the list is read again
    const int asked = host.count("GET", "/models");
    h.backend.handleEvent({{"id", 0}, {"type", "models"}, {"payload", QVariantMap{{"provider_id", "pv_q"}}}});
    QTRY_COMPARE(host.count("GET", "/models"), asked + 1);

    // Settings → Models: untested, then under test (the Test button busy)
    done = false;
    AppHarness s(host.url(), "dark", 1100, 500);
    s.backend.m_providers = h.backend.m_providers;
    QVariantMap untested = qwen.toVariantMap();
    untested["caps"] = QVariantMap{{"context", 262000}, {"note", "not tested yet: model call failed: connection refused"}};
    s.backend.m_models = {untested};
    s.backend.m_modelsLoaded = true;
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) { // (what it reads stays as set here)
        if (req.method == "GET" && req.path == "/providers") {
            body = QJsonDocument(QJsonArray::fromVariantList(s.backend.m_providers)).toJson();
            return true;
        }
        if (req.method == "GET" && req.path == "/models") {
            body = QJsonDocument(QJsonArray::fromVariantList(s.backend.m_models)).toJson();
            return true;
        }
        return false;
    };
    QVERIFY2(s.load("Rectangle { color: Ui.bg; ModelsPane { objectName: \"mp\"; x: 20; y: 20; width: 1060 } }"), qPrintable(s.warnings.join("\n")));
    QMetaObject::invokeMethod(s.find("mp"), "setOpen", Q_ARG(QVariant, "pv_q"), Q_ARG(QVariant, true));
    // its background test failed: the reason in its row, and Re-test
    QTRY_VERIFY(s.texts().contains("last test: connection refused"));
    QVERIFY(!s.showing("untestedChip"));
    QCOMPARE(s.showing("testModel")->property("text").toString(), QString("Re-test"));
    s.shot("models-failing");
    // not tested yet: says so, and Test
    untested["caps"] = QVariantMap{{"context", 262000}};
    s.backend.m_models = {untested};
    s.backend.m_modelsLoaded = true;
    emit s.backend.modelsChanged();
    QTRY_VERIFY(s.showing("untestedChip"));
    QCOMPARE(s.showing("untestedChip")->property("text").toString(), QString("untested"));
    QCOMPARE(s.showing("testModel")->property("text").toString(), QString("Test"));
    s.shot("models-untested");
    untested["testing"] = true;
    s.backend.m_models = {untested};
    s.backend.m_modelsLoaded = true;
    emit s.backend.modelsChanged();
    QTRY_COMPARE(s.showing("untestedChip")->property("text").toString(), QString("testing"));
    s.shot("models-testing");
    s.backend.m_models = {tested.toVariantMap()};
    s.backend.m_modelsLoaded = true;
    emit s.backend.modelsChanged();
    QTRY_VERIFY(!s.showing("untestedChip"));
    QVERIFY(!s.showing("testModel")); // (passed: Re-test moves to the row menu)
    s.shot("models-tested");
    // Re-test from its menu, and it fails: why, in red, and Re-test inline, until a later test passes
    auto served = host.custom;
    host.custom = [&](const MockGitHost::Req &req, int &status, QByteArray &body) {
        if (req.method == "POST" && req.path == "/models/test") {
            status = 502;
            body = R"({"error":"model call failed: read timeout"})";
            return true;
        }
        return served(req, status, body);
    };
    s.click(s.showing("modelMenu"));
    QTRY_VERIFY(s.showing("rowMenu_test"));
    QTest::qWait(250); // (its opening transition)
    QTest::keyClick(&s.view, Qt::Key_Down); // (the keys reach it at once: Down lights Re-test, Enter picks it)
    QTest::keyClick(&s.view, Qt::Key_Return);
    QTRY_VERIFY2(s.texts().contains("last test: read timeout"), qPrintable(s.texts()));
    QCOMPARE(s.showing("testModel")->property("text").toString(), QString("Re-test"));
    host.custom = served;
    QVariantMap passed = tested.toVariantMap();
    passed["tested"] = QDateTime::currentMSecsSinceEpoch() + 60000; // (the server's background test, after it)
    s.backend.m_models = {passed};
    emit s.backend.modelsChanged();
    QTRY_VERIFY(!s.texts().contains("last test:"));
    QVERIFY(!s.showing("testModel"));
}

// The model picker reads the list again when it opens; one that changes under it leaves the
// highlight on the same model, not on the row another now has.
void SwitchboardTests::pickerKeepsItsModel() {
    MockGitHost host;
    AppHarness h(host.url(), "dark", 1000, 760);
    stubMentionModels(h.backend);
    const QString current = h.backend.m_models[1].toMap().value("id").toString();
    h.backend.m_threads.insert("t1", QVariantMap{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"model_id", current}});
    h.backend.m_threadId = "t1";
    QVERIFY2(h.load("Item { ModelPicker { objectName: \"mp\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QTRY_COMPARE(host.count("GET", "/models"), 1);
    QCOMPARE(mp->property("highlightedId").toString(), current);
    h.backend.m_models.prepend(QVariantMap{{"id", "pv_w/claude-opus-6"}, {"name", "claude-opus-6"}, {"provider_id", "pv_w"}, {"caps", QVariantMap{{"tools", true}}}});
    emit h.backend.modelsChanged();
    QTRY_COMPARE(mp->property("highlightedId").toString(), current);
    QCOMPARE(mp->property("targetId").toString(), current);
    QVERIFY(h.texts().contains("Opus 6"));

    // the highlighted one went: the chat's own again
    const QVariantList all = h.backend.m_models;
    mp->setProperty("targetId", "pv_w/gone");
    emit h.backend.modelsChanged();
    QTRY_COMPARE(mp->property("targetId").toString(), current);
    // opened before the list came: the chat's own once it's there
    QMetaObject::invokeMethod(mp, "close");
    QTRY_VERIFY(!mp->property("visible").toBool());
    h.backend.m_models.clear();
    emit h.backend.modelsChanged();
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QCOMPARE(mp->property("targetId").toString(), QString());
    h.backend.m_models = all;
    emit h.backend.modelsChanged();
    QTRY_COMPARE(mp->property("targetId").toString(), current);
    QCOMPARE(mp->property("highlightedId").toString(), current);
    QVERIFY2(h.bad().isEmpty(), qPrintable(h.bad().join("\n")));
}

// The model picker's effort row stays with the model chosen by keyboard while the mouse
// travels over other rows to reach it; a click on a level sets only the effort.
void SwitchboardTests::effortRowIgnoresHover() {
    MockGitHost host;
    QList<QJsonObject> patches;
    QJsonObject thread{{"id", "t1"}, {"project_id", "p"}, {"kind", "chat"}, {"status", "idle"}, {"model_id", "pv_w/claude-opus-5-5"}, {"effort", ""}};
    host.custom = [&](const MockGitHost::Req &req, int &, QByteArray &body) {
        if (req.method == "PATCH" && req.path == "/threads/t1") {
            patches << req.body;
            for (const QString &k : req.body.keys()) thread[k] = req.body[k];
            body = QJsonDocument(thread).toJson();
            return true;
        }
        return false;
    };
    AppHarness h(host.url(), "dark", 1000, 760);
    stubMentionModels(h.backend);
    h.backend.m_threads.insert("t1", thread.toVariantMap());
    h.backend.m_threadId = "t1";
    QVERIFY2(h.load("Item { ModelPicker { objectName: \"mp\" } }"), qPrintable(h.warnings.join("\n")));
    QObject *mp = h.find("mp");
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    QTest::qWait(300);
    QQuickItem *box = h.showing("effortBox");
    QVERIFY(box && h.showing("effortRow"));
    const qreal boxY = box->mapToScene(QPointF(0, 0)).y();
    // the mouse down the list, over haiku (no levels) and others
    QQuickItem *haiku = nullptr;
    for (QQuickItem *i : itemsNamed(h.view.contentItem(), ""))
        if (i->inherits("QQuickText") && i->property("text").toString() == "Haiku 5" && i->isVisible()) haiku = i;
    QVERIFY(haiku);
    const QPoint over = haiku->mapToScene(QPointF(haiku->width() / 2, haiku->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, over);
    QTRY_COMPARE(mp->property("highlightedId").toString(), QString("pv_w/claude-haiku-5"));
    QCOMPARE(mp->property("targetId").toString(), QString("pv_w/claude-opus-5-5")); // the row didn't follow
    QVERIFY(h.showing("effortRow"));
    QCOMPARE(box->mapToScene(QPointF(0, 0)).y(), boxY); // nothing moved
    // on to the level, and a click: only the effort changes, on the chat's model
    QQuickItem *high = nullptr;
    for (QQuickItem *i : itemsNamed(h.showing("effortRow"), ""))
        if (i->inherits("QQuickText") && i->property("text").toString() == "High") high = i;
    QVERIFY(high);
    const QPoint at = high->mapToScene(QPointF(high->width() / 2, high->height() / 2)).toPoint();
    QTest::mouseMove(&h.view, QPoint(at.x(), (over.y() + at.y()) / 2));
    QTest::mouseMove(&h.view, at);
    QTest::mouseClick(&h.view, Qt::LeftButton, {}, at);
    QTRY_COMPARE(patches.size(), 1);
    QCOMPARE(QJsonDocument(patches[0]).toJson(QJsonDocument::Compact), QByteArray(R"({"effort":"high"})"));
    // and a model with none, chosen by keyboard: the room stays, saying so
    QMetaObject::invokeMethod(mp, "open");
    QTRY_VERIFY(mp->property("opened").toBool());
    h.key(Qt::Key_Down);
    QTRY_COMPARE(mp->property("targetId").toString(), QString("pv_w/claude-haiku-5"));
    QVERIFY(!h.showing("effortRow"));
    QVERIFY(h.texts().contains("This model has no effort levels to choose from."));
    h.shot("model-picker-effort-none");
}
