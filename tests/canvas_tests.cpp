#include "switchboard_tests.h"

#ifdef Q_OS_UNIX
#include <cstring>
#include <sys/resource.h>
#endif

// The comment pop-up on its own: where it goes (above the part, below it without room, at
// the edge with no caret when the part is out of sight) and the message it writes for one
// comment (the same text as Android's composeComment).
void SwitchboardTests::canvasComposerPlacesAndComposes() {
    QmlHarness h(900, 700);
    QVERIFY2(h.load("import QtQuick\nItem { CanvasComposer { objectName: \"cc\"; anchors.fill: parent } }"), qPrintable(h.warnings.join("\n")));
    QObject *cc = h.find("cc");
    QVERIFY(cc);
    auto place = [&](const QVariant &r, const QVariantList &area, int w, int hh) {
        QVariant out;
        QMetaObject::invokeMethod(cc, "place", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, r), Q_ARG(QVariant, QVariant(area)),
                                  Q_ARG(QVariant, w), Q_ARG(QVariant, hh));
        return out.value<QJSValue>().toVariant().toMap();
    };
    const QVariantList area{0, 34, 900, 666};
    // room above: above it, centred on it, pointing
    QVariantMap p = place(QVariantList{300, 400, 200, 60}, area, 340, 150);
    QCOMPARE(p.value("y").toDouble(), 400.0 - 10 - 150);
    QCOMPARE(p.value("x").toDouble(), 400.0 - 170);
    QCOMPARE(p.value("below").toBool(), false);
    QCOMPARE(p.value("pointing").toBool(), true);
    QCOMPARE(p.value("caret").toDouble(), 170.0);
    // no room above (under the bar): below it
    p = place(QVariantList{300, 60, 200, 60}, area, 340, 150);
    QCOMPARE(p.value("y").toDouble(), 60.0 + 60 + 10);
    QCOMPARE(p.value("below").toBool(), true);
    QCOMPARE(p.value("pointing").toBool(), true);
    // near the right edge: kept in, the caret still on the part
    p = place(QVariantList{820, 400, 60, 40}, area, 340, 150);
    QCOMPARE(p.value("x").toDouble(), 900.0 - 340 - 8);
    QCOMPARE(p.value("caret").toDouble(), 850.0 - (900 - 340 - 8));
    // as tall as the canvas: inside its top, no caret
    p = place(QVariantList{100, 0, 300, 2000}, area, 340, 150);
    QCOMPARE(p.value("pointing").toBool(), false);
    QVERIFY(p.value("y").toDouble() >= 34 + 8);
    // out of sight below, and above: at that edge, no caret
    p = place(QVariantList{300, 900, 200, 60}, area, 340, 150);
    QCOMPARE(p.value("pointing").toBool(), false);
    QCOMPARE(p.value("y").toDouble(), 700.0 - 150 - 8);
    p = place(QVariantList{300, -300, 200, 60}, area, 340, 150);
    QCOMPARE(p.value("pointing").toBool(), false);
    QCOMPARE(p.value("y").toDouble(), 34.0 + 8);
    // not known: at the bottom, centred
    p = place(QVariant(), area, 340, 150);
    QCOMPARE(p.value("pointing").toBool(), false);
    QCOMPARE(p.value("x").toDouble(), 280.0);

    auto compose = [&](const QString &title, const QString &id, const QString &label, const QString &note, int version = 3) {
        QVariant out;
        QMetaObject::invokeMethod(cc, "compose", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, title), Q_ARG(QVariant, "ar_canvas"),
                                  Q_ARG(QVariant, version), Q_ARG(QVariant, id), Q_ARG(QVariant, label), Q_ARG(QVariant, note));
        return out.toString();
    };
    QCOMPARE(compose("Fernwood: autumn storefront", "A3", "Hero buttons", "  One button, in terracotta\n"),
             QString("Feedback on [Fernwood: autumn storefront](artifact:ar_canvas) v3, A3 \"Hero buttons\":\n\nOne button, in terracotta"));
    // a whole artboard; a name with quotes, brackets and new lines; a title with brackets
    QCOMPARE(compose("[Draft] storefront", "B", "Product", "Too busy.\n\nDrop the badges."),
             QString("Feedback on [(Draft) storefront](artifact:ar_canvas) v3, artboard B \"Product\":\n\nToo busy.\n\nDrop the badges."));
    // the title on one line (as core.ArtifactLink), at most 120 characters; none: the id
    QCOMPARE(compose("  Two\n lines\t", "A1", "", "ok"), QString("Feedback on [Two lines](artifact:ar_canvas) v3, A1:\n\nok"));
    QCOMPARE(compose(QString(300, 't'), "A1", "", "ok"), "Feedback on [" + QString(119, 't') + "…](artifact:ar_canvas) v3, A1:\n\nok");
    QCOMPARE(compose(QString(118, 't') + QString::fromUcs4(U"\U0001F600") + "uvw", "A1", "", "ok"), // (the cut never halves a character)
             "Feedback on [" + QString(118, 't') + "…](artifact:ar_canvas) v3, A1:\n\nok");
    QCOMPARE(compose("", "A1", "", "ok"), QString("Feedback on [ar_canvas](artifact:ar_canvas) v3, A1:\n\nok"));
    // white space as JavaScript's \s (Android's composeComment runs the same vectors): NBSP,
    // U+2028 and U+FEFF are spaces, U+0085 isn't
    QCOMPARE(compose(QString::fromUtf8("T\u00a0x"), "A1", QString::fromUtf8("a\u00a0b\u2028c\ufeffd\u0085e"), "ok"),
             QString::fromUtf8("Feedback on [T x](artifact:ar_canvas) v3, A1 \"a b c d\u0085e\":\n\nok"));
    QCOMPARE(compose("T", "C2", "The \"coupon\"\n [field] `x`", "ok", 0), QString("Feedback on [T](artifact:ar_canvas) v1, C2 \"The coupon field x\":\n\nok"));
    QCOMPARE(compose("T", "C2", QString(200, 'l'), "ok"), "Feedback on [T](artifact:ar_canvas) v3, C2 \"" + QString(80, 'l') + "\":\n\nok");
    QCOMPARE(compose("T", "C2", "", "ok"), QString("Feedback on [T](artifact:ar_canvas) v3, C2:\n\nok"));
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// The message for the comments, one or several, in the cases all sides share
// (switchboard-core: docs/site/reference/fixtures/canvas-comments.json, copied by hand):
// its exact text, and the models it mentions.
void SwitchboardTests::canvasCommentsMessageMatchesTheSharedCases() {
    QFile f(QFINDTESTDATA("canvas-comments/canvas-comments.json"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    const QJsonArray cases = QJsonDocument::fromJson(f.readAll()).object().value("cases").toArray();
    QVERIFY(cases.size() >= 8);
    QmlHarness h(900, 700);
    QVERIFY2(h.load("import QtQuick\nItem { CanvasComposer { objectName: \"cc\" } CanvasQueue { id: q; objectName: \"q\" } property alias q: q }"), qPrintable(h.warnings.join("\n")));
    QObject *cc = h.find("cc"), *q = h.find("q");
    QVERIFY(cc && q);
    for (const QJsonValue &v : cases) {
        const QJsonObject one = v.toObject();
        QVariantList items;
        for (const QJsonValue &cv : one.value("comments").toArray()) {
            QVariantMap m = cv.toObject().toVariantMap();
            m["id"] = m.take("part");
            items << m;
        }
        QVariant text, mentions;
        QMetaObject::invokeMethod(cc, "composeAll", Q_RETURN_ARG(QVariant, text), Q_ARG(QVariant, one.value("title").toString()),
                                  Q_ARG(QVariant, one.value("artifact").toString()), Q_ARG(QVariant, QVariant(items)));
        QCOMPARE(text.toString(), one.value("message").toString());
        QMetaObject::invokeMethod(q, "unionOf", Q_RETURN_ARG(QVariant, mentions), Q_ARG(QVariant, QVariant(items)));
        if (mentions.metaType() == QMetaType::fromType<QJSValue>())
            mentions = mentions.value<QJSValue>().toVariant();
        QCOMPARE(QJsonArray::fromVariantList(mentions.toList()), one.value("mentions").toArray());
    }
    QVERIFY2(h.warnings.isEmpty(), qPrintable(h.warnings.join("\n")));
}

// A design canvas talks to the app over the sb-canvas bridge. Drag pans; with the comment
// tool (C) a click on a part of the design opens the app's own pop-up above it; Enter adds
// the comment to the ones that wait, and its part gets a numbered pin. Nothing is sent until
// "Review and send", then Send: one message with all of them to the chat that made the canvas,
// with no grants. The pin opens what was sent. Esc closes the pop-up, then leaves comment mode, then the view. What the page says
// is checked. A canvas from the skill's old template (v1) isn't hosted: it keeps its own panel.
void SwitchboardTests::canvasCommentsGoThroughTheApp() {
    MainWindowHarness mw;
    QVERIFY(mw.ready);
    seedWindow(mw.backend, mw.pid);
    QFile canvasFile(QString(FIXTURES "/server-canvas.html"));
    QVERIFY(canvasFile.open(QIODevice::ReadOnly));
    const QString canvas = QString::fromUtf8(canvasFile.readAll());
    QFile oldFile(QFINDTESTDATA("readme-canvas.html"));
    QVERIFY(oldFile.open(QIODevice::ReadOnly));
    const QString oldCanvas = QString::fromUtf8(oldFile.readAll());
    QStringList postedTo;
    QList<QJsonObject> posted;
    mw.custom = [&](const MockGitHost::Req &r, int &, QByteArray &out) {
        if (r.method == "GET" && (r.path == "/artifacts/ar_canvas" || r.path == "/artifacts/ar_old")) {
            const bool old = r.path.endsWith("old");
            out = QJsonDocument(QJsonObject{{"id", old ? "ar_old" : "ar_canvas"}, {"thread_id", "h2"}, {"title", "Fernwood: autumn storefront"},
                                            {"kind", "html"}, {"version", 3}, {"latest", 3}, {"author", "h2"}, {"content", old ? oldCanvas : canvas}, {"canvas", old ? 0 : 2}}).toJson();
            return true;
        }
        if (r.method == "POST" && r.path.endsWith("/messages")) {
            postedTo << r.path;
            posted << r.body;
            out = "{}";
            return true;
        }
        return false;
    };
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1480, 1000);
    mw.backend.removeCanvasNotes("ar_canvas"); // (an earlier test's)
    mw.backend.openArtifact("ar_canvas", 0, false, true);
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QVERIFY(viewer);
    QTRY_VERIFY(viewer->property("opened").toBool());
    QObject *big = viewer->property("panel").value<QObject *>();
    QTRY_VERIFY_WITH_TIMEOUT(big->property("canvas").toBool(), 20000);
    QVERIFY(itemsNamed(qobject_cast<QQuickItem *>(big), "canvasFeedback").isEmpty()); // (no side panel)
    QQuickItem *cc = itemsNamed(qobject_cast<QQuickItem *>(big), "canvasComposer").value(0);
    QVERIFY(cc);
    QQuickItem *card = itemsNamed(cc, "canvasComposerCard").value(0);
    QQuickItem *input = itemsNamed(cc, "canvasComposerInput").value(0);
    QVERIFY(card && input);
    QQuickItem *web = nullptr;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        if (!web && i->inherits("QQuickWebEngineView"))
            web = i;
        for (QQuickItem *c : i->childItems())
            find(c);
    };
    find(qobject_cast<QQuickItem *>(big));
    QVERIFY(web);
    auto js = [&](const QString &code) { QMetaObject::invokeMethod(web, "runJavaScript", Q_ARG(QString, code)); };
    // a value from the page (runJavaScript's answer, through a callback the engine makes)
    QObject holder;
    QQmlEngine::setObjectOwnership(&holder, QQmlEngine::CppOwnership);
    const QJSValue keep = engine->evaluate("(function (h) { return function (r) { h.objectName = JSON.stringify(r === undefined ? null : r) } })")
                              .call({engine->newQObject(&holder)});
    auto ask = [&](const QString &code) -> QString {
        holder.setObjectName("\x01");
        QMetaObject::invokeMethod(web, "runJavaScript", Q_ARG(QString, code), Q_ARG(QJSValue, keep));
        if (!QTest::qWaitFor([&] { return holder.objectName() != "\x01"; }, 10000))
            return "(no answer)";
        return holder.objectName();
    };
    // the page's own pointer handlers, as a mouse: a move over a part, or a click on it
    auto at = [&](const QString &id, const QString &how) {
        js(QStringLiteral(R"((function () {
  Element.prototype.setPointerCapture = function () {};
  var vp = document.getElementById('viewport'), el = null, id = '%1';
  if (/^[A-Z]$/.test(id)) document.querySelectorAll('.artboard').forEach(function (a) { if (a.getAttribute('data-artboard') === id) el = a.shadowRoot.querySelector('.sb-frame'); });
  else document.querySelectorAll('.artboard').forEach(function (a) { el = el || a.shadowRoot.querySelector('[data-region="' + id + '"]'); });
  var r = el.getBoundingClientRect();
  var x = r.left + r.width / 2, y = /^[A-Z]$/.test(id) ? r.bottom - 12 : r.top + r.height / 2;
  var o = { bubbles: true, composed: true, clientX: x, clientY: y, button: 0, pointerId: 7, pointerType: 'mouse', isPrimary: true };
  var t = el.getRootNode().elementFromPoint(x, y) || el;
  t.dispatchEvent(new PointerEvent('pointermove', o));
  if ('%2' === 'click') { t.dispatchEvent(new PointerEvent('pointerdown', o)); vp.dispatchEvent(new PointerEvent('pointerup', o)); }
})())").arg(id, how));
    };
    // the part picked, with where it is (r) and the canvas area (area), kept apart in the panel
    auto pick = [&] {
        QVariantMap m = big->property("pick").value<QJSValue>().toVariant().toMap();
        if (!m.isEmpty()) {
            m["r"] = big->property("pickR").value<QJSValue>().toVariant();
            m["area"] = big->property("pickArea").value<QJSValue>().toVariant();
        }
        return m;
    };
    // (the app tells the page it's hosted once it said it's ready: a call into it, answered in turn)
    QTRY_COMPARE(ask("[document.getElementById('toolPan').getAttribute('aria-pressed'), document.body.classList.contains('hosted')]"), QString("[\"true\",true]"));
    QTRY_VERIFY_WITH_TIMEOUT(!web->property("covered").toBool(), 20000); // (and it shows)

    // drag mode (the default): a click on a part opens nothing
    mw.shot(w, "canvas-drag-mode");
    at("A3", "click");
    QTest::qWait(400);
    QVERIFY(!big->property("commentOpen").toBool());
    // C, a real key press, straight after the canvas opened: the comment tool
    QTest::keyClick(w, Qt::Key_C);
    QTRY_COMPARE(big->property("canvasTool").toString(), QString("comment"));
    QCOMPARE(ask("document.getElementById('viewport').classList.contains('comment')"), QString("true"));
    at("A3", "hover");
    QTRY_COMPARE(ask("document.getElementById('sbHover').classList.contains('on') && document.querySelector('#sbHover .sb-chip').textContent"), QString("\"A3Hero buttons\""));
    QTest::qWait(150);
    mw.shot(w, "canvas-comment-hover");

    // a click on it: the pop-up, above it, pointing at it, the keyboard in it
    at("A3", "click");
    QTRY_VERIFY(big->property("commentOpen").toBool());
    QCOMPARE(pick().value("id").toString(), QString("A3"));
    QCOMPARE(pick().value("label").toString(), QString("Hero buttons"));
    QCOMPARE(cc->property("toTitle").toString(), QString("Write the release notes")); // the chat that made it, not the one open
    const QVariantList r = pick().value("r").toList();
    QCOMPARE(r.size(), 4);
    QTRY_VERIFY(card->opacity() > 0.99);
    QVERIFY2(card->y() + card->height() <= r.at(1).toDouble() - 8, qPrintable(QString("card bottom %1, part top %2").arg(card->y() + card->height()).arg(r.at(1).toDouble())));
    QVERIFY(card->x() <= r.at(0).toDouble() + r.at(2).toDouble() && card->x() + card->width() >= r.at(0).toDouble());
    QVERIFY(itemsNamed(cc, "canvasComposerCaret").value(0)->isVisible());
    QTRY_VERIFY(input->hasActiveFocus());
    QCOMPARE(ask("document.getElementById('sbActive').classList.contains('on')"), QString("true"));
    // typed: a "c" is a c (the page's C isn't the composer's); Shift+Enter is a new line
    mw.type(w, "One button, in terracotta");
    QTest::keyClick(w, Qt::Key_Return, Qt::ShiftModifier);
    mw.type(w, "Drop the outline");
    QCOMPARE(input->property("text").toString(), QString("One button, in terracotta\nDrop the outline"));
    QCOMPARE(big->property("canvasTool").toString(), QString("comment"));
    QCOMPARE(itemsNamed(cc, "canvasComposerTo").value(0)->property("text").toString(), QString("Waits until you send"));
    mw.shot(w, "canvas-comment-open");

    // the view moves (a zoom): the pop-up follows its part
    const double before = card->y();
    js("document.getElementById('zoomOut').click()");
    QTRY_VERIFY(qAbs(card->y() - before) > 4);
    QTRY_VERIFY(card->y() + card->height() <= pick().value("r").toList().at(1).toDouble() - 8 || !itemsNamed(cc, "canvasComposerCaret").value(0)->isVisible());
    // the canvas gets shorter (a phone's keyboard): the page says where things are now, and
    // keeps the part in sight
    const double tall = pick().value("area").toList().at(3).toDouble();
    w->resize(1480, 560);
    QTRY_VERIFY(pick().value("area").toList().at(3).toDouble() < tall - 200);
    const auto partInSight = [&] {
        const QVariantList pr = pick().value("r").toList(), pa = pick().value("area").toList();
        return pr.at(1).toDouble() >= pa.at(1).toDouble() && pr.at(1).toDouble() <= pa.at(1).toDouble() + pa.at(3).toDouble();
    };
    QTRY_VERIFY2_WITH_TIMEOUT(partInSight(), qPrintable(QJsonDocument::fromVariant(pick()).toJson(QJsonDocument::Compact)), 5000);
    QTRY_VERIFY(card->opacity() > 0.99);
    w->resize(1480, 1000);
    QTRY_VERIFY(qAbs(pick().value("area").toList().at(3).toDouble() - tall) < 2);

    // Enter adds it: nothing is sent, the pop-up goes, the part has its pin, the bar counts it
    const QString pinsCode = "[].map.call(document.querySelectorAll('.sb-pin'), function (p) { return p.getAttribute('data-for') + p.textContent })";
    input->forceActiveFocus();
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(!big->property("commentOpen").toBool());
    QTRY_COMPARE(ask(pinsCode), QString("[\"A31\"]"));
    QCOMPARE(ask("document.getElementById('sbActive').classList.contains('on')"), QString("false"));
    QQuickItem *panelItem = qobject_cast<QQuickItem *>(big);
    QQuickItem *bar = itemsNamed(panelItem, "canvasQueueBar").value(0);
    QTRY_VERIFY(bar && bar->isVisible());
    QCOMPARE(itemsNamed(bar, "canvasQueueCount").value(0)->property("text").toString(), QString("1 comment"));
    mw.shot(w, "canvas-queue-bar");

    // another part
    at("C2", "click");
    QTRY_COMPARE(pick().value("id").toString(), QString("C2"));
    QTRY_VERIFY(input->hasActiveFocus());
    QCOMPARE(input->property("text").toString(), QString());
    mw.type(w, "Say why a code failed");
    QTest::keyClick(w, Qt::Key_Enter);
    QTRY_VERIFY(!big->property("commentOpen").toBool());
    QTRY_COMPARE(ask(pinsCode), QString("[\"A31\",\"C22\"]"));

    // a click outside any region: the whole artboard. Another part takes the pop-up over: what
    // was typed waits, and is in the field again on the next click
    at("B", "click");
    QTRY_COMPARE(pick().value("id").toString(), QString("B"));
    QCOMPARE(pick().value("label").toString(), QString("Product"));
    QTRY_VERIFY(input->hasActiveFocus());
    mw.type(w, "Too busy");
    at("C1", "click");
    QTRY_COMPARE(pick().value("id").toString(), QString("C1"));
    QCOMPARE(input->property("text").toString(), QString());
    at("B", "click");
    QTRY_COMPARE(pick().value("id").toString(), QString("B"));
    QCOMPARE(input->property("text").toString(), QString("Too busy"));
    QCOMPARE(itemsNamed(cc, "canvasComposerTo").value(0)->property("text").toString(), QString("Editing · not sent yet"));
    QTRY_VERIFY(input->hasActiveFocus());
    mw.type(w, ".");
    mw.shot(w, "canvas-queue-editing");

    // "Review and send" takes what is still open, and lists them; its button sends them all
    clickOn(w, itemsNamed(bar, "canvasQueueReview").value(0));
    QQuickItem *list = itemsNamed(panelItem, "canvasQueueList").value(0);
    QTRY_VERIFY(list && list->property("open").toBool());
    QVERIFY(!big->property("commentOpen").toBool());
    QTRY_COMPARE(itemsNamed(list, "canvasQueueRow").size(), 3);
    QCOMPARE(itemsNamed(list, "canvasQueueTo").value(0)->property("text").toString(), QString("They go to Write the release notes as one message."));
    QQuickItem *sendAll = itemsNamed(list, "canvasQueueSend").value(0);
    QCOMPARE(sendAll->property("text").toString(), QString("Send 3 comments to Write the release notes"));
    QTRY_VERIFY(list->opacity() > 0.99);
    mw.shot(w, "canvas-queue-list");
    QCOMPARE(posted.size(), 0); // (nothing left before that press)
    clickOn(w, sendAll);
    QTRY_COMPARE(posted.size(), 1);
    QCOMPARE(postedTo.at(0), QString("/threads/h2/messages"));
    QCOMPARE(posted.at(0).value("text").toString(),
             QString("Feedback on [Fernwood: autumn storefront](artifact:ar_canvas), 3 comments to apply together:\n\n"
                     "- v3, A3 \"Hero buttons\":\n  One button, in terracotta\n  Drop the outline\n\n"
                     "- v3, C2 \"Coupon field\":\n  Say why a code failed\n\n"
                     "- v3, artboard B \"Product\":\n  Too busy."));
    QCOMPARE(posted.at(0).value("grant").toObject().value("push").toBool(true), false);
    QCOMPARE(posted.at(0).value("grant").toObject().value("pr").toBool(true), false);
    QVERIFY(!posted.at(0).value("now").toBool()); // (a busy chat queues it, as any message)
    QVERIFY(!posted.at(0).contains("mentions"));
    // sent: the list and the bar go, the pins stay
    QTRY_VERIFY(!list->property("open").toBool());
    QTRY_VERIFY(!bar->isVisible());
    QTRY_COMPARE(ask(pinsCode), QString("[\"A31\",\"C22\",\"B3\"]"));
    QCOMPARE(mw.backend.canvasNotes("ar_canvas"), QVariantMap());
    QTRY_VERIFY(!list->isVisible());
    mw.shot(w, "canvas-comment-pins");

    // the pin opens what was sent on its part, for a follow-up (with either tool)
    QTRY_VERIFY(web->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_H); // (the canvas has the keys again once the pop-up went)
    QTRY_COMPARE(big->property("canvasTool").toString(), QString("pan"));
    // (a press of the user's: picks are taken again, and the page has had its release)
    ask("window.__ups = 0, window.addEventListener('pointerup', function () { window.__ups++ }, true), 1");
    QTest::mouseClick(w, Qt::LeftButton, {}, web->mapToScene(QPointF(4, web->height() - 4)).toPoint());
    QTRY_VERIFY(!big->property("pickGated").toBool());
    QTRY_COMPARE(ask("window.__ups"), QString("1"));
    js(R"((function () {
  var p = document.querySelector('.sb-pin[data-for="A3"]'), r = p.getBoundingClientRect();
  var o = { bubbles: true, composed: true, clientX: r.left + 8, clientY: r.top + 8, button: 0, pointerId: 7, pointerType: 'mouse', isPrimary: true };
  p.dispatchEvent(new PointerEvent('pointerdown', o)); document.getElementById('viewport').dispatchEvent(new PointerEvent('pointerup', o));
})())");
    QTRY_COMPARE(pick().value("id").toString(), QString("A3"));
    QCOMPARE(cc->property("history").toList().size(), 1);
    QCOMPARE(cc->property("history").toList().at(0).toMap().value("text").toString(), QString("One button, in terracotta\nDrop the outline"));
    QCOMPARE(input->property("placeholderText").toString(), QString("Add a follow-up…"));
    QTest::qWait(200);
    mw.shot(w, "canvas-comment-history");

    // Esc: the pop-up goes, the view stays; with the comment tool on, Esc leaves it first
    QTRY_VERIFY(input->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!big->property("commentOpen").toBool());
    QVERIFY(viewer->property("opened").toBool());
    QMetaObject::invokeMethod(big, "page", Q_ARG(QVariant, "tool"), Q_ARG(QVariant, "comment"), Q_ARG(QVariant, QVariant()));
    QTRY_COMPARE(ask("document.getElementById('toolComment').getAttribute('aria-pressed')"), QString("\"true\""));
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_COMPARE(big->property("canvasTool").toString(), QString("pan"));
    QVERIFY(viewer->property("opened").toBool());
    // (the app took the tool off: the next Esc would be the view's, whatever the page says,
    // until the user clicks the canvas again)
    QVERIFY(big->property("escFree").toBool());
    QTest::mouseClick(w, Qt::LeftButton, {}, web->mapToScene(QPointF(web->width() - 20, web->height() - 20)).toPoint());
    QTRY_VERIFY(!big->property("escFree").toBool());
    QTest::qWait(500);

    // the page's word is checked: an id that isn't like A1 (or A) is dropped, a long label
    // cut, a box that isn't four numbers not used
    js(QStringLiteral("console.info('sb-canvas ' + JSON.stringify({t:'pick',id:'<b>x</b>',label:'bad',r:[1,2,3,4]}))"));
    js(QStringLiteral("console.info('sb-canvas ' + JSON.stringify({t:'pick',id:'B2',label:'%1',r:[1,'2',3,4],vp:[0,34,1000]}))").arg(QString(200, 'x')));
    QTRY_COMPARE(pick().value("id").toString(), QString("B2"));
    QCOMPARE(pick().value("label").toString().size(), 80);
    QVERIFY(pick().value("r").isNull());
    QVERIFY(pick().value("area").isNull());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!big->property("commentOpen").toBool());
    QCOMPARE(posted.size(), 1);
    // opened and put away in one breath (a page can say both at once): the keyboard isn't
    // left in the hidden field, the canvas keeps it
    QVERIFY(QMetaObject::invokeMethod(big, "openComposer", Q_ARG(QVariant, QString("B2")), Q_ARG(QVariant, QString("Price")), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QString())));
    QVERIFY(big->property("commentOpen").toBool());
    QVERIFY(QMetaObject::invokeMethod(big, "closeComposer", Q_ARG(QVariant, false)));
    QVERIFY(!big->property("commentOpen").toBool());
    QCoreApplication::processEvents();
    QCoreApplication::processEvents();
    QVERIFY(!input->hasActiveFocus());
    // with the pop-up gone and the Move tool on, Esc (the canvas has the keys) closes the view
    QTRY_VERIFY(web->hasActiveFocus());
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("opened").toBool());

    // an older canvas (the skill's old template): not hosted, its own Feedback panel stays
    mw.backend.openArtifact("ar_old", 0, false, true);
    QTRY_COMPARE(big->property("a").toMap().value("id").toString(), QString("ar_old"));
    web = nullptr;
    QTRY_VERIFY((find(qobject_cast<QQuickItem *>(big)), web != nullptr));
    // loaded and drawn (the view may be the one before, reloading on a 0 ms timer: covered
    // first), then a while more: a page saying it's ready says so as it loads
    QTRY_VERIFY(web->property("covered").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(!web->property("covered").toBool() && !web->property("loading").toBool(), 20000);
    QTest::qWait(500);
    QVERIFY(!big->property("canvas").toBool());
    QCOMPARE(big->property("sentLog").value<QJSValue>().toVariant().toMap().value("order").toList().size(), 0); // (another artifact: its own)
    QVERIFY2(mw.ownWarnings().isEmpty(), qPrintable(mw.ownWarnings()));
}

// With the Move tool, a pin opens its part's comment (one that waits: to change it), and a click
// anywhere off the pop-up lets it go. One comment alone is the message it always was.
void SwitchboardTests::canvasPinOpensItsComment() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("A3", "One button"));
    QTRY_VERIFY(c.web->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_H);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("pan"));
    // (the user's tap on the pin: the app sees the press, so picks are taken again)
    QVERIFY(c.userClick([&] { return QPointF(4, c.web->height() - 4); }));
    c.js(R"((function () {
  var p = document.querySelector('.sb-pin[data-for="A3"]'), r = p.getBoundingClientRect();
  var o = { bubbles: true, composed: true, clientX: r.left + 8, clientY: r.top + 8, button: 0, pointerId: 7, pointerType: 'mouse', isPrimary: true };
  p.dispatchEvent(new PointerEvent('pointerdown', o)); document.getElementById('viewport').dispatchEvent(new PointerEvent('pointerup', o));
})())");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QCOMPARE(c.input->property("text").toString(), QString("One button"));
    QVERIFY(c.cc->property("editing").toBool());
    c.at("B", "click"); // (Move: a part isn't picked, the pop-up goes)
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    QTRY_COMPARE(c.ask("document.getElementById('sbActive').classList.contains('on')"), QString("false"));
    QCOMPARE(c.texts(), QStringList{"One button"});
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QCOMPARE(c.posted.at(0).value("text").toString(),
             QString("Feedback on [Fernwood: autumn storefront](artifact:ar_canvas) v3, A3 \"Hero buttons\":\n\nOne button"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A part can have several comments that wait: its pop-up lists them (a click edits one) over a
// field for the next. Emptied, a comment goes (with Undo); Discard asks once more, away
// from the pointer; from the list one is edited and the list comes back; at 50, Add is refused
// and what was typed stays.
void SwitchboardTests::canvasQueueEditsRemovesAndDiscards() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    c.put("ar_other", "<!doctype html><html><body><p>Other</p></body></html>");
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("A3", "One"));
    // "+": a second one on the same part
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QTRY_COMPARE(c.input->property("text").toString(), QString("One"));
    QTRY_VERIFY(c.card->opacity() > 0.99);
    clickOn(c.w, itemsNamed(c.cc, "canvasComposerAnother").value(0));
    QTRY_COMPARE(c.input->property("text").toString(), QString());
    QCOMPARE(c.cc->property("waiting").toList().size(), 1);
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "Two");
    c.mw.shot(c.w, "canvas-queue-two-on-a-part");
    // (the same part clicked again: what's typed stays, and the keys come back to it)
    c.web->forceActiveFocus();
    QTRY_VERIFY(!c.input->hasActiveFocus());
    c.at("A3", "click");
    QTRY_VERIFY(c.input->hasActiveFocus());
    QCOMPARE(c.input->property("text").toString(), QString("Two"));
    QCOMPARE(c.texts(), QStringList{"One"});
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    QVERIFY(c.add("C2", "Three"));
    QCOMPARE(c.texts(), (QStringList{"One", "Two", "Three"}));
    // its row in the pop-up: to edit; Esc keeps the edit
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QCOMPARE(c.input->property("text").toString(), QString());
    QTRY_COMPARE(itemsNamed(c.cc, "canvasComposerWaitingRow").size(), 2);
    QTRY_VERIFY(c.card->opacity() > 0.99);
    clickOn(c.w, itemsNamed(c.cc, "canvasComposerWaitingRow").value(1));
    QTRY_COMPARE(c.input->property("text").toString(), QString("Two"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "!");
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    QCOMPARE(c.texts(), (QStringList{"One", "Two!", "Three"}));
    QCOMPARE(c.posted.size(), 0);

    // the list: edit one, and the list is back; remove one, Undo puts it where it was
    QVERIFY(c.review());
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueEdit").value(0));
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QVERIFY(!c.list()->property("open").toBool());
    QTRY_COMPARE(c.input->property("text").toString(), QString("One"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "?");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(c.list()->property("open").toBool());
    QCOMPARE(c.texts(), (QStringList{"One?", "Two!", "Three"}));
    QVERIFY(settledOn(*c.w, itemsNamed(c.list(), "canvasQueueRemove").value(1)));
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueRemove").value(1));
    QTRY_COMPARE(c.texts(), (QStringList{"One?", "Three"}));
    QQuickItem *undo = itemsNamed(c.list(), "canvasQueueUndo").value(0);
    QTRY_VERIFY(undo && undo->isVisible());
    QVERIFY(settledOn(*c.w, undo));
    c.mw.shot(c.w, "canvas-queue-removed");
    clickOn(c.w, undo);
    QTRY_COMPARE(c.texts(), (QStringList{"One?", "Two!", "Three"}));
    QVERIFY(!undo->isVisible());
    // Esc closes the list first, then it's the canvas's
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.list()->property("open").toBool());
    QVERIFY(c.viewer->property("opened").toBool());

    // emptied: it goes, and the toast's Undo brings it back
    c.at("C2", "click");
    QTRY_COMPARE(c.pickId(), QString("C2"));
    QTRY_COMPARE(c.input->property("text").toString(), QString("Three"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_A, Qt::ControlModifier);
    QTest::keyClick(c.w, Qt::Key_Backspace);
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_COMPARE(c.texts(), (QStringList{"One?", "Two!"}));
    QCOMPARE(c.toast(), QString("Comment on C2 removed"));
    QMetaObject::invokeMethod(c.big->findChild<QObject *>("canvasQueue"), "undo", Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()));
    QCOMPARE(c.texts(), (QStringList{"One?", "Two!", "Three"}));

    // 50: no more by Add, and the words stay in the field
    QVariantList many;
    for (int i = 0; i < 50; ++i)
        many << QVariantMap{{"uid", QString("u%1").arg(i)}, {"id", "B1"}, {"label", "Photo"}, {"version", 3}, {"text", QString("n%1").arg(i)}, {"mentions", QVariantList()}};
    QMetaObject::invokeMethod(c.big->findChild<QObject *>("canvasQueue"), "write", Q_ARG(QVariant, QString("ar_canvas")), Q_ARG(QVariant, QVariant(many)));
    c.at("C3", "click");
    QTRY_COMPARE(c.pickId(), QString("C3"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "one more");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.toast(), QString("50 comments wait already: send these first."));
    QVERIFY(c.big->property("commentOpen").toBool());
    QCOMPARE(c.input->property("text").toString(), QString("one more"));
    QCOMPARE(c.texts().size(), 50);
    c.cc->setProperty("text", "");
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());

    // Discard: asked once more, elsewhere (a double click wipes nothing)
    QQuickItem *bar = itemsNamed(qobject_cast<QQuickItem *>(c.big), "canvasQueueBar").value(0);
    QQuickItem *discard = itemsNamed(bar, "canvasQueueDiscard").value(0);
    const QPoint where = discard->mapToScene(QPointF(discard->width() / 2, discard->height() / 2)).toPoint();
    QTest::mouseClick(c.w, Qt::LeftButton, {}, where);
    QTRY_COMPARE(itemsNamed(bar, "canvasQueueCount").value(0)->property("text").toString(), QString("Discard all 50?"));
    c.mw.shot(c.w, "canvas-queue-discard");
    QTest::mouseClick(c.w, Qt::LeftButton, {}, where); // (a double click's second)
    QCOMPARE(c.texts().size(), 50);
    if (bar->property("asking").toBool())
        clickOn(c.w, itemsNamed(bar, "canvasQueueKeep").value(0));
    QTRY_VERIFY(!bar->property("asking").toBool());
    QCOMPARE(c.texts().size(), 50);
    QMetaObject::invokeMethod(c.big, "editComment", Q_ARG(QVariant, QString("u0")));
    QTRY_COMPARE(c.input->property("text").toString(), QString("n0"));
    clickOn(c.w, itemsNamed(bar, "canvasQueueDiscard").value(0));
    QTRY_VERIFY(bar->property("asking").toBool());
    clickOn(c.w, itemsNamed(bar, "canvasQueueDiscardAll").value(0));
    QTRY_COMPARE(c.texts().size(), 0);
    QTRY_VERIFY(!c.big->property("commentOpen").toBool()); // (the one being edited went with them)
    QTRY_VERIFY(!bar->isVisible());
    QTRY_COMPARE(c.ask("document.querySelectorAll('.sb-pin').length"), QString("0"));
    QCOMPARE(c.attempts.size(), 0);

    // the last one, emptied from the list: no list is left for its Undo, so the toast has it
    QVERIFY(c.add("C3", "Total first"));
    QVERIFY(c.review());
    QVERIFY(settledOn(*c.w, itemsNamed(c.list(), "canvasQueueEdit").value(0)));
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueEdit").value(0));
    QTRY_COMPARE(c.input->property("text").toString(), QString("Total first"));
    c.cc->setProperty("text", "");
    QTRY_VERIFY(c.input->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_COMPARE(c.texts().size(), 0);
    QTRY_COMPARE(c.toast(), QString("Comment on C3 removed"));
    QVERIFY(!c.list()->property("open").toBool());
    // its Undo is its own, whatever was removed since
    QVERIFY(c.add("C2", "Say why"));
    auto *queue = c.big->findChild<QObject *>("canvasQueue");
    QMetaObject::invokeMethod(queue, "remove", Q_ARG(QVariant, c.mw.backend.canvasNotes("ar_canvas").value("items").toList().value(0).toMap().value("uid")));
    QCOMPARE(c.texts().size(), 0);
    auto *hint = c.big->findChild<QQuickItem *>("artifactToast");
    hint->property("onAction").value<QJSValue>().call();
    QCOMPARE(c.texts(), QStringList{"Total first"});
    // from another artifact too, and back on its own canvas
    c.at("C3", "click");
    QTRY_COMPARE(c.pickId(), QString("C3"));
    c.cc->setProperty("text", "");
    QTRY_VERIFY(c.input->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.texts().size(), 0);
    c.mw.backend.openArtifact("ar_other", 0, false, true);
    QTRY_COMPARE(c.big->property("a").toMap().value("id").toString(), QString("ar_other"));
    hint->property("onAction").value<QJSValue>().call();
    QCOMPARE(c.texts().size(), 0);
    QVERIFY(c.open("ar_canvas"));
    QCOMPARE(c.texts(), QStringList{"Total first"});
    // emptied, then the list opened: its own Undo is the only one
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("C2", "Say why"));
    c.at("C3", "click");
    QTRY_COMPARE(c.pickId(), QString("C3"));
    c.cc->setProperty("text", "");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.texts(), QStringList{"Say why"});
    QVERIFY(hint->property("shown").toBool());
    QVERIFY(c.review());
    QVERIFY(!hint->property("shown").toBool());
    // away and back, the list has no Undo of it any more: the toast's stays
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.list()->property("open").toBool());
    QVERIFY(c.add("C3", "Smaller"));
    c.at("C3", "click");
    QTRY_COMPARE(c.pickId(), QString("C3"));
    c.cc->setProperty("text", "");
    QTRY_VERIFY(c.input->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.texts(), QStringList{"Say why"});
    c.mw.backend.openArtifact("ar_other", 0, false, true);
    QTRY_COMPARE(c.big->property("a").toMap().value("id").toString(), QString("ar_other"));
    QVERIFY(c.open("ar_canvas"));
    QVERIFY(c.review());
    hint->property("onAction").value<QJSValue>().call();
    QCOMPARE(c.texts(), (QStringList{"Say why", "Smaller"}));
    QMetaObject::invokeMethod(queue, "remove", Q_ARG(QVariant, c.mw.backend.canvasNotes("ar_canvas").value("items").toList().value(1).toMap().value("uid")));
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.list()->property("open").toBool());
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    // it's about its canvas: another one's deletion leaves it, its own takes it away
    c.at("C2", "click");
    QTRY_COMPARE(c.pickId(), QString("C2"));
    c.cc->setProperty("text", "");
    QTRY_VERIFY(c.input->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.texts().size(), 0);
    c.mw.backend.openArtifact("ar_other", 0, false, true);
    QTRY_COMPARE(c.big->property("a").toMap().value("id").toString(), QString("ar_other"));
    c.mw.backend.artifactsAreGone({"ar_other"});
    QVERIFY(hint->property("shown").toBool());
    c.mw.backend.artifactsAreGone({"ar_canvas"});
    QVERIFY(!hint->property("shown").toBool());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// While comments wait, or one is being written, an agent's new version only says it's there: the
// canvas stays on the one the comments are about. Closed and started again, they're all there.
// Once they're sent, the next version is followed again.
void SwitchboardTests::canvasQueueHoldsTheVersionAndSurvives() {
    const QString canvas = CanvasRig::fixture("server-canvas.html");
    {
        CanvasRig c;
        c.put("ar_canvas", canvas);
        QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
        QTest::keyClick(c.w, Qt::Key_C);
        QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
        QTRY_VERIFY(!c.mw.backend.property("artifactHeld").toBool());
        c.at("A3", "click");
        QTRY_COMPARE(c.pickId(), QString("A3"));
        QVERIFY(c.mw.backend.property("artifactHeld").toBool()); // (the pop-up alone holds it)
        QTRY_VERIFY(c.input->hasActiveFocus());
        c.mw.type(c.w, "One");
        c.agentSaves("ar_canvas", 4);
        QTRY_COMPARE(c.big->property("a").toMap().value("latest").toInt(), 4);
        QCOMPARE(c.big->property("a").toMap().value("version").toInt(), 3);
        QVERIFY(c.big->property("commentOpen").toBool());
        QTest::keyClick(c.w, Qt::Key_Return);
        QTRY_COMPARE(c.texts(), QStringList{"One"});
        c.agentSaves("ar_canvas", 5);
        QTRY_COMPARE(c.big->property("a").toMap().value("latest").toInt(), 5);
        QCOMPARE(c.big->property("a").toMap().value("version").toInt(), 3);
        QCOMPARE(itemsNamed(qobject_cast<QQuickItem *>(c.big), "artifactOlder").value(0)->property("text").toString(), QString("v5 is ready. You're still on v3."));
        QVERIFY(c.add("C2", "Two"));
        QVERIFY(c.review());
        QVERIFY(itemsNamed(c.list(), "canvasQueueVersion").value(0)->isVisible());
        c.mw.shot(c.w, "canvas-queue-older");
        // the user steps to the newest by hand, and comments there: each keeps its own version
        QTest::keyClick(c.w, Qt::Key_Escape);
        QTRY_VERIFY(!c.list()->property("open").toBool());
        const auto press = [&](const char *name) { clickOn(c.w, itemsNamed(qobject_cast<QQuickItem *>(c.big), name).value(0)); };
        const auto shows = [&] { return c.big->property("a").toMap().value("version").toInt(); };
        press("artifactStepNewer");
        QTRY_COMPARE(shows(), 4);
        press("artifactStepOlder");
        QTRY_COMPARE(shows(), 3);
        press("artifactOlder");
        QTRY_COMPARE(shows(), 5);
        // half written as the view closes: kept too, and the window says so
        QVERIFY(c.open("ar_canvas"));
        QTest::keyClick(c.w, Qt::Key_C);
        QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
        c.at("B", "click");
        QTRY_COMPARE(c.pickId(), QString("B"));
        QTRY_VERIFY(c.input->hasActiveFocus());
        c.mw.type(c.w, "Three");
        QMetaObject::invokeMethod(c.viewer, "close");
        QTRY_VERIFY(!c.viewer->property("opened").toBool());
        QTRY_COMPARE(c.w->findChild<QObject *>("toast")->property("message").toString(), QString("3 comments kept, not sent"));
        QTRY_VERIFY(!c.mw.backend.property("artifactHeld").toBool());
        QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
    }
    // the app started again (another window, another backend, the same disk)
    CanvasRig c;
    c.keepNotes = true;
    c.put("ar_canvas", canvas, 5);
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QCOMPARE(c.texts(), (QStringList{"One", "Two", "Three"}));
    QTRY_COMPARE(c.ask("document.querySelectorAll('.sb-pin').length"), QString("3"));
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QCOMPARE(c.posted.at(0).value("text").toString(),
             QString("Feedback on [Fernwood: autumn storefront](artifact:ar_canvas), 3 comments to apply together:\n\n"
                     "- v3, A3 \"Hero buttons\":\n  One\n\n- v3, C2 \"Coupon field\":\n  Two\n\n- v5, artboard B \"Product\":\n  Three"));
    QTRY_VERIFY(!c.mw.backend.property("artifactHeld").toBool());
    c.agentSaves("ar_canvas", 6);
    QTRY_COMPARE(c.big->property("a").toMap().value("version").toInt(), 6);
    QTRY_VERIFY_WITH_TIMEOUT(c.big->property("canvas").toBool(), 20000);
    const auto openOn = [&](const QString &uid) {
        QMetaObject::invokeMethod(c.big, "openComposer", Q_ARG(QVariant, QString("B2")), Q_ARG(QVariant, QString("Price")), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, QVariant()), Q_ARG(QVariant, uid));
    };
    // v7 is on its way when the user begins to comment: v6 stays
    bool held = false;
    c.duringGet = [&] { openOn(QString()); held = c.mw.backend.property("artifactHeld").toBool(); };
    c.agentSaves("ar_canvas", 7);
    QTRY_VERIFY(held);
    QTRY_COMPARE(c.big->property("a").toMap().value("latest").toInt(), 7);
    c.cc->setProperty("text", "Waits");
    QMetaObject::invokeMethod(c.big, "addComment");
    QCOMPARE(c.texts(), QStringList{"Waits"});
    QCOMPARE(c.big->property("a").toMap().value("version").toInt(), 6);
    // deleted: its comments go with it, the one open in the pop-up too, and nothing offers an Undo
    openOn(c.mw.backend.canvasNotes("ar_canvas").value("items").toList().value(0).toMap().value("uid").toString());
    QCOMPARE(c.cc->property("text").toString(), QString("Waits"));
    c.mw.backend.artifactsAreGone({"ar_canvas"});
    QVERIFY(!c.big->property("commentOpen").toBool());
    QVERIFY2(!c.toast().contains("removed"), qPrintable(c.toast()));
    c.mw.backend.closeArtifact();
    QCOMPARE(c.mw.backend.canvasNotes("ar_canvas"), QVariantMap());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// H, V and C are the canvas's only// H, V and C are the canvas's only outside the design's own fields: a key typed into a field
// inside an artboard (its shadow root) stays the field's.
void SwitchboardTests::canvasKeysLeaveTheDesignsFields() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QCOMPARE(c.ask(R"((function () {
  var f = null;
  document.querySelectorAll('.artboard').forEach(function (a) { f = f || a.shadowRoot.querySelector('[data-region="C2"]'); });
  var i = document.createElement('input'); i.id = 'coupon'; f.appendChild(i); i.focus();
  return f.getRootNode().activeElement === i;
})())"), QString("true"));
    QTRY_VERIFY(c.web->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_C);
    QTest::keyClick(c.w, Qt::Key_H);
    QTRY_COMPARE(c.ask("(function () { var v = ''; document.querySelectorAll('.artboard').forEach(function (a) { var i = a.shadowRoot.getElementById('coupon'); if (i) v = i.value; }); return v; })()"), QString("\"ch\""));
    QCOMPARE(c.big->property("canvasTool").toString(), QString("pan"));
    QCOMPARE(c.ask("document.getElementById('toolPan').getAttribute('aria-pressed')"), QString("\"true\""));
    // (out of the field, C is the tool again)
    c.js("document.activeElement && document.activeElement.blur(); document.querySelectorAll('.artboard').forEach(function (a) { var i = a.shadowRoot.getElementById('coupon'); if (i) i.blur(); })");
    QTest::qWait(200);
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// The user opens another version while the pop-up is open: the comment stays on the version (and the
// name) it was picked on, and a part the new version hasn't says so; the draft is kept.
void SwitchboardTests::canvasCommentKeepsItsVersion() {
    CanvasRig c;
    const QString canvas = CanvasRig::fixture("server-canvas.html");
    c.put("ar_canvas", canvas);
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "Keep one");
    // v4 still has A3: the pop-up stays on it and says the comment is on v3
    c.put("ar_canvas", canvas, 4);
    c.mw.backend.openArtifact("ar_canvas", 0, false, true);
    QTRY_COMPARE(c.big->property("a").toMap().value("version").toInt(), 4);
    QTRY_VERIFY_WITH_TIMEOUT(c.big->property("canvas").toBool(), 20000);
    QTRY_COMPARE(itemsNamed(c.cc, "canvasComposerMissing").value(0)->isVisible(), true);
    QCOMPARE(c.big->property("pickedOn").toString(), QString("On v3, where it was picked."));
    QVERIFY(c.big->property("pickMissing").toString().isEmpty());
    // v5: A3 is gone (its region mark taken off)
    QString v5 = canvas;
    QVERIFY(v5.contains("data-region=\"A3\""));
    v5.replace("data-region=\"A3\"", "data-was=\"A3\"");
    c.put("ar_canvas", v5, 5);
    c.mw.backend.openArtifact("ar_canvas", 0, false, true);
    QTRY_COMPARE(c.big->property("a").toMap().value("version").toInt(), 5);
    QTRY_VERIFY_WITH_TIMEOUT(c.big->property("canvas").toBool(), 20000);
    QTRY_VERIFY(!c.big->property("pickMissing").toString().isEmpty());
    QCOMPARE(c.big->property("pickMissing").toString(), QString("A3 isn't in v5: the comment is on v3, where it was picked."));
    QVERIFY(itemsNamed(c.cc, "canvasComposerMissing").value(0)->isVisible());
    QVERIFY(c.big->property("commentOpen").toBool());
    QCOMPARE(c.input->property("text").toString(), QString("Keep one"));
    c.mw.shot(c.w, "canvas-comment-missing");
    c.input->forceActiveFocus();
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.texts(), QStringList{"Keep one"});
    // (and again, from the list)
    QVERIFY(c.review());
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueEdit").value(0));
    QTRY_COMPARE(c.big->property("pickMissing").toString(), QString("A3 isn't in v5: the comment is on v3, where it was picked."));
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(c.list()->property("open").toBool());
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QCOMPARE(c.posted.at(0).value("text").toString(),
             QString("Feedback on [Fernwood: autumn storefront](artifact:ar_canvas) v3, A3 \"Hero buttons\":\n\nKeep one"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A send that fails keeps every comment and says why, with Try again (the same message to the
// server: one client id); edited first, it's another message. While it goes the ones in it are
// locked, and one added meanwhile waits for the next send.
void SwitchboardTests::canvasFailedSendKeepsTheQueue() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("C2", "Say why"));
    QVERIFY(c.add("A3", "One"));
    c.failNext = 1;
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.attempts.size(), 1);
    QQuickItem *error = itemsNamed(c.list(), "canvasQueueErrorText").value(0);
    QTRY_VERIFY(error->isVisible());
    QCOMPARE(error->property("text").toString(), QString("Not sent: the server is restarting. Both are kept."));
    QCOMPARE(c.texts(), (QStringList{"Say why", "One"}));
    QQuickItem *send = itemsNamed(c.list(), "canvasQueueSend").value(0);
    QCOMPARE(send->property("text").toString(), QString("Try again"));
    c.mw.shot(c.w, "canvas-queue-failed");
    // closed and opened, it still says so; tried again and failing again: the same client id
    c.failNext = 1;
    clickOn(c.w, send);
    QTRY_COMPARE(c.attempts.size(), 2);
    const QString cid = c.attempts.at(0).value("client_id").toString();
    QVERIFY(!cid.isEmpty() && cid.size() <= 64);
    QCOMPARE(c.attempts.at(1).value("client_id").toString(), cid);
    QTRY_VERIFY(error->isVisible());
    // edited: no error left, another message
    QVERIFY(settledOn(*c.w, itemsNamed(c.list(), "canvasQueueEdit").value(1)));
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueEdit").value(1));
    QTRY_COMPARE(c.input->property("text").toString(), QString("One"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, ", please");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(c.list()->property("open").toBool());
    QVERIFY(!error->isVisible());
    // one more while it goes: it stays, the two in the message can't be changed meanwhile
    bool locked = false, added = false;
    c.duringSend = [&] {
        locked = !itemsNamed(c.list(), "canvasQueueEdit").value(0)->isEnabled() && !itemsNamed(c.list(), "canvasQueueRemove").value(1)->isEnabled();
        QMetaObject::invokeMethod(c.big, "closeList");
        added = c.add("C3", "Total first");
    };
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QVERIFY(locked);
    QVERIFY(added);
    QVERIFY(c.posted.at(0).value("text").toString().endsWith("  Say why\n\n- v3, A3 \"Hero buttons\":\n  One, please"));
    QVERIFY(c.posted.at(0).value("client_id").toString() != cid);
    QTRY_COMPARE(c.texts(), QStringList{"Total first"});
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 2);
    QVERIFY(c.posted.at(1).value("text").toString().endsWith("v3, C3 \"Pay button\":\n\nTotal first") || c.posted.at(1).value("text").toString().endsWith("\n\nTotal first"));
    QTRY_COMPARE(c.texts(), QStringList());

    // one half typed when the send gets through: its field keeps the keyboard
    QVERIFY(c.add("C3", "Smaller"));
    bool typing = false;
    c.duringSend = [&] {
        QMetaObject::invokeMethod(c.big, "closeList");
        c.at("C2", "click");
        typing = QTest::qWaitFor([&] { return c.pickId() == "C2" && c.input->hasActiveFocus(); }, 10000);
        c.mw.type(c.w, "Half ");
    };
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 3);
    QVERIFY(typing);
    QTRY_COMPARE(c.texts(), QStringList());
    QVERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "typed");
    QCOMPARE(c.input->property("text").toString(), QString("Half typed"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// "@" in a canvas comment opens the chat composer's model picker (MentionPicker: by account,
// filtered as typed), and the comment, still to the canvas's chat, carries its tokens as the
// message's `mentions`, as the composer sends them; without one, no `mentions` at all. Esc
// closes the list only, an @ in an address opens nothing, Backspace takes a token out whole,
// a waiting comment keeps its tokens, a click on the list never reaches the page under it, a
// gone model stops the send with why, and a coordinator's canvas says what a mention does there.
void SwitchboardTests::canvasCommentMentionsAModel() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    stubMentionModels(c.mw.backend);
    emit c.mw.backend.modelsChanged();
    QVariantMap h2 = c.mw.backend.m_threads.value("h2").toMap();
    h2["model_id"] = "pv_w/claude-haiku-5";
    c.mw.backend.m_threads.insert("h2", h2);
    emit c.mw.backend.threadsChanged();
    QQuickItem *panel = itemsNamed(c.cc, "mentionPanel").value(0);
    QQuickItem *list = itemsNamed(c.cc, "mentionList").value(0);
    QQuickItem *to = itemsNamed(c.cc, "canvasComposerTo").value(0);
    QVERIFY(panel && list && to);
    auto open = [&] { return c.cc->property("mentionListOpen").toBool(); };
    auto text = [&] { return c.input->property("text").toString(); };
    auto payload = [&] {
        QVariant out;
        QMetaObject::invokeMethod(c.cc, "payload", Q_RETURN_ARG(QVariant, out), Q_ARG(QVariant, text()));
        const QVariant list = out.metaType() == QMetaType::fromType<QJSValue>() ? out.value<QJSValue>().toVariant() : out;
        return QJsonDocument(QJsonArray::fromVariantList(list.toList())).toJson(QJsonDocument::Compact);
    };
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    QCOMPARE(to->property("text").toString(), QString("Waits until you send"));
    QVERIFY(!c.cc->property("coordinator").toBool());
    QCOMPARE(c.cc->property("chatModel").toString(), QString("pv_w/claude-haiku-5"));

    // an @ in an address opens nothing; "@opus per": the one model, Enter puts its token in
    c.mw.type(c.w, "mail me@op");
    QTest::qWait(100);
    QVERIFY(!open());
    c.cc->setProperty("text", "");
    c.mw.type(c.w, "@");
    QTRY_VERIFY(open());
    QTRY_VERIFY(panel->isVisible());
    QCOMPARE(list->property("count").toInt(), 7); // (every model, by account; the Color row is the chat composer's only)
    c.mw.type(c.w, "opus per");
    QTRY_COMPARE(list->property("count").toInt(), 1);
    c.mw.shot(c.w, "canvas-comment-models");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(!open());
    QCOMPARE(text(), QString("@Claude Opus 5.5 · Personal "));
    QVERIFY(c.big->property("commentOpen").toBool()); // (Enter put the token in: nothing added)
    QCOMPARE(c.texts().size(), 0);
    c.mw.type(c.w, "make it terracotta");
    c.mw.shot(c.w, "canvas-comment-model-token");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QCOMPARE(c.postedTo.at(0), QString("/threads/h2/messages"));
    QCOMPARE(c.posted.at(0).value("text").toString(),
             QString("Feedback on [Fernwood: autumn storefront](artifact:ar_canvas) v3, A3 \"Hero buttons\":\n\n@Claude Opus 5.5 · Personal make it terracotta"));
    QCOMPARE(c.posted.at(0).value("grant").toObject().value("push").toBool(), false);
    QCOMPARE(QJsonDocument(c.posted.at(0).value("mentions").toArray()).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"model_id":"pv_p/claude-opus-5-5","text":"@Claude Opus 5.5 · Personal"}])"));

    // the next comment, with no @: no mentions field at all
    QVERIFY(c.add("C2", "Say why"));
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 2);
    QVERIFY(!c.posted.at(1).contains("mentions"));

    // Esc closes the list, not the pop-up; Backspace takes a token out whole
    c.at("C1", "click");
    QTRY_COMPARE(c.pickId(), QString("C1"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "@cl");
    QTRY_VERIFY(open());
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!open());
    QVERIFY(c.big->property("commentOpen").toBool());
    QCOMPARE(text(), QString("@cl"));
    c.cc->setProperty("text", "");
    c.mw.type(c.w, "ask @haiku");
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTest::keyClick(c.w, Qt::Key_Tab);
    QCOMPARE(text(), QString("ask @Claude Haiku 5 "));
    QTest::keyClick(c.w, Qt::Key_Backspace);
    QTest::keyClick(c.w, Qt::Key_Backspace);
    QCOMPARE(text(), QString("ask "));
    QCOMPARE(payload(), QByteArray("[]"));
    // a click on the list's row picks it, the field keeps the keyboard; a click on the list's
    // head is the list's (never the page's: the pop-up stays on its part)
    c.mw.type(c.w, "@sonnet");
    QTRY_COMPARE(list->property("count").toInt(), 1);
    QTest::qWait(400); // (the list has slid in)
    QTest::mouseClick(c.w, Qt::LeftButton, {}, panel->mapToScene(QPointF(panel->width() - 30, 14)).toPoint());
    QTest::qWait(300);
    QVERIFY(open());
    QCOMPARE(c.pickId(), QString("C1"));
    QTest::mouseClick(c.w, Qt::LeftButton, {}, list->mapToScene(QPointF(list->width() / 2, list->height() - 19)).toPoint());
    QTRY_COMPARE(text(), QString("ask @Claude Sonnet 5 "));
    QTRY_VERIFY(!open());
    QTRY_VERIFY(c.input->hasActiveFocus());
    QCOMPARE(c.pickId(), QString("C1"));
    c.mw.type(c.w, "too");
    // waiting, it keeps its token: away and back (and no list comes back with it)
    c.at("C2", "click");
    QTRY_COMPARE(c.pickId(), QString("C2"));
    QCOMPARE(text(), QString());
    c.at("C1", "click");
    QTRY_COMPARE(c.pickId(), QString("C1"));
    QCOMPARE(text(), QString("ask @Claude Sonnet 5 too"));
    QTRY_COMPARE(payload(), QByteArray(R"([{"model_id":"pv_p/claude-sonnet-5","text":"@Claude Sonnet 5"}])"));
    QVERIFY(!open());
    // its model gone: the pop-up says so, and so does the list, where nothing can be sent
    QVariantList models = c.mw.backend.m_models;
    models.removeAt(3);
    c.mw.backend.m_models = models;
    c.mw.backend.m_modelsLoaded = true;
    emit c.mw.backend.modelsChanged();
    QTRY_COMPARE(to->property("text").toString(), QString("A mentioned model is gone: replace it to send"));
    c.mw.shot(c.w, "canvas-comment-model-gone");
    QVERIFY(c.review());
    QCOMPARE(itemsNamed(c.list(), "canvasQueueWhy").value(0)->property("text").toString(), QString("A model named on C1 is gone: edit the comment to replace it."));
    QVERIFY(!itemsNamed(c.list(), "canvasQueueSend").value(0)->isEnabled());
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueEdit").value(0));
    QTRY_COMPARE(c.input->property("text").toString(), QString("ask @Claude Sonnet 5 too"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    // loaded with none left: every token's model is gone; before they're loaded, none is
    c.mw.backend.m_models = QVariantList();
    emit c.mw.backend.modelsChanged();
    QCoreApplication::processEvents();
    QCOMPARE(to->property("text").toString(), QString("A mentioned model is gone: replace it to send"));
    QVERIFY(c.cc->property("goneMention").toBool());
    c.mw.backend.m_modelsLoaded = false;
    emit c.mw.backend.modelsChanged();
    QTRY_COMPARE(to->property("text").toString(), QString("Editing · not sent yet"));
    QVERIFY(!c.cc->property("goneMention").toBool());
    c.mw.backend.m_models = twoAccounts();
    c.mw.backend.m_modelsLoaded = true;
    emit c.mw.backend.modelsChanged();
    QTRY_COMPARE(to->property("text").toString(), QString("Editing · not sent yet"));
    // the canvas's chat archived: the open one, the coordinator, gets it (a mention starts an agent there)
    h2["archived"] = true;
    c.mw.backend.m_threads.insert("h2", h2);
    emit c.mw.backend.threadsChanged();
    QTRY_VERIFY(c.cc->property("coordinator").toBool());
    c.mw.type(c.w, " @gpt");
    QTRY_VERIFY(open());
    c.mw.shot(c.w, "canvas-comment-models-coordinator");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(c.list()->property("open").toBool()); // (it was opened from the list)
    QVERIFY(c.sendAll()); // (two models: a coordinator takes them)
    QTRY_COMPARE(c.posted.size(), 3);
    QCOMPARE(c.postedTo.at(2), QString("/threads/main/messages"));
    QCOMPARE(QJsonDocument(c.posted.at(2).value("mentions").toArray()).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"model_id":"pv_p/claude-sonnet-5","text":"@Claude Sonnet 5"},{"model_id":"pv_o/openai/gpt-6","text":"@GPT-6"}])"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A comment's models stay with it: a send that fails after another artifact was opened is said
// where the user is, and the comments wait on that canvas with their tokens; and the same words
// to another chat (the canvas's chat archived meanwhile, so the open chat) are another message,
// with its own client id.
void SwitchboardTests::canvasFailureAfterLeavingIsSaid() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    c.put("ar_other", "<!doctype html><html><body><p>Other</p></body></html>");
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    stubMentionModels(c.mw.backend);
    emit c.mw.backend.modelsChanged();
    QObject *toast = c.w->findChild<QObject *>("toast");
    QVERIFY(toast);
    const QByteArray opus = R"([{"model_id":"pv_w/claude-opus-5-5","text":"@Claude Opus 5.5 · Work"}])";
    auto sent = [&](int i) { return QJsonDocument(c.attempts.at(i).value("mentions").toArray()).toJson(QJsonDocument::Compact); };
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "@opus work");
    QTRY_VERIFY(c.cc->property("mentionListOpen").toBool());
    QTest::keyClick(c.w, Qt::Key_Return);
    c.mw.type(c.w, "bigger");
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_COMPARE(c.texts(), QStringList{"@Claude Opus 5.5 · Work bigger"});
    // another artifact opened while it's sent, and the send fails
    c.failNext = 1;
    c.duringSend = [&] {
        c.mw.backend.openArtifact("ar_other", 0, false, true);
        QTest::qWaitFor([&] { return c.big->property("a").toMap().value("id").toString() == "ar_other"; }, 5000);
    };
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.big->property("a").toMap().value("id").toString(), QString("ar_other"));
    QTRY_COMPARE(toast->property("message").toString(), QString("Comment not sent: the server is restarting. It is kept."));
    QCOMPARE(c.texts(), QStringList());
    QVERIFY(c.open("ar_canvas"));
    QCOMPARE(c.texts(), QStringList{"@Claude Opus 5.5 · Work bigger"});
    QVERIFY(!c.big->property("commentOpen").toBool());
    // the view closed while it's sent
    toast->setProperty("message", "");
    c.failNext = 1;
    c.duringSend = [&] { QMetaObject::invokeMethod(c.viewer, "close"); };
    QVERIFY(c.sendAll());
    QTRY_VERIFY(!c.viewer->property("opened").toBool());
    QTRY_COMPARE(toast->property("message").toString(), QString("Comment not sent: the server is restarting. It is kept."));
    QTRY_VERIFY(c.big->property("a").toMap().value("id").toString().isEmpty()); // (the close plays out)
    QCOMPARE(c.attempts.at(1).value("client_id").toString(), c.attempts.at(0).value("client_id").toString()); // (a retry of the same text)
    QCOMPARE(sent(1), opus);
    QVERIFY(c.open("ar_canvas"));
    // sent while another artifact shows: it leaves that canvas's queue all the same
    c.duringSend = [&] {
        c.mw.backend.openArtifact("ar_other", 0, false, true);
        QVERIFY(QTest::qWaitFor([&] { return c.big->property("a").toMap().value("id").toString() == "ar_other"; }, 5000));
    };
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QTRY_VERIFY2(toast->property("message").toString().startsWith("Comment sent to "), qPrintable(toast->property("message").toString()));
    QCOMPARE(sent(2), opus);
    QTRY_COMPARE(c.mw.backend.canvasNotes("ar_canvas"), QVariantMap());
    QVERIFY(c.open("ar_canvas"));
    QCOMPARE(c.texts(), QStringList());
    // fails on its way to the canvas's chat, that chat is archived, and the retry goes to the open one
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("C2", "Say why"));
    c.failNext = 1;
    QVERIFY(c.sendAll());
    QTRY_VERIFY(itemsNamed(c.list(), "canvasQueueErrorText").value(0)->isVisible());
    QCOMPARE(c.attempts.size(), 4);
    QVariantMap h2 = c.mw.backend.m_threads.value("h2").toMap();
    h2["archived"] = true;
    c.mw.backend.m_threads.insert("h2", h2);
    emit c.mw.backend.threadsChanged();
    QTRY_COMPARE(itemsNamed(c.list(), "canvasQueueTo").value(0)->property("text").toString(), QString("They go to Main chat as one message."));
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 2);
    QCOMPARE(c.postedTo.at(1), QString("/threads/main/messages"));
    QCOMPARE(c.posted.at(1).value("text").toString(), c.attempts.at(3).value("text").toString());
    QVERIFY(!c.attempts.at(4).value("client_id").toString().isEmpty());
    QVERIFY(c.attempts.at(4).value("client_id").toString() != c.attempts.at(3).value("client_id").toString());

    // the artifact deleted while they're sent, and the send fails: they went with it, and nothing says they're kept
    QVERIFY(c.open("ar_canvas"));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("C2", "Shorter"));
    c.failNext = 1;
    c.duringSend = [&] {
        c.mw.backend.handleEvent(QVariantMap{{"type", "artifacts_deleted"}, {"project_id", c.mw.pid}, {"payload", QVariantMap{{"ids", QVariantList{"ar_canvas"}}, {"by", "user"}}}});
    };
    QVERIFY(c.sendAll());
    QTRY_COMPARE(toast->property("message").toString(), QString("Comment not sent: the server is restarting."));
    QCOMPARE(c.mw.backend.canvasNotes("ar_canvas"), QVariantMap());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// Two models across the comments to an agent's or a plain chat (the server takes one a message
// outside the coordinator): the list says which comment names which and sends nothing; with one
// of them taken out they go, with the other as the mention.
// And the models' list goes under the pop-up when the pop-up is near the canvas's top.
void SwitchboardTests::canvasCommentsWithTwoModelsSayWhy() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    stubMentionModels(c.mw.backend);
    emit c.mw.backend.modelsChanged();
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    // (a part at the canvas's top: its pop-up is under it, and the models' list under the pop-up)
    c.at("A1", "click");
    QTRY_COMPARE(c.pickId(), QString("A1"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.mw.type(c.w, "@");
    QTRY_VERIFY(c.cc->property("mentionListOpen").toBool());
    QQuickItem *panel = itemsNamed(c.cc, "mentionPanel").value(0);
    QVERIFY(panel);
    QTRY_VERIFY(panel->isVisible());
    QVERIFY(panel->mapToItem(c.cc, QPointF(0, 0)).y() >= c.card->y() + c.card->height());
    QVERIFY(panel->mapToItem(c.cc, QPointF(0, panel->height())).y() <= c.cc->height());
    c.mw.shot(c.w, "canvas-comment-models-below");
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.cc->property("mentionListOpen").toBool());
    c.cc->setProperty("text", "");
    auto naming = [&](const QString &part, const QString &model, const QString &text) {
        c.at(part, "click");
        QTRY_COMPARE(c.pickId(), part);
        QTRY_VERIFY(c.input->hasActiveFocus());
        c.mw.type(c.w, model);
        QTRY_VERIFY(c.cc->property("mentionListOpen").toBool());
        QTest::keyClick(c.w, Qt::Key_Return);
        c.mw.type(c.w, text);
        QTest::keyClick(c.w, Qt::Key_Return);
        QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    };
    naming("A3", "@opus work", "too dark?");
    naming("C2", "@gpt", "is this readable?");
    QCOMPARE(c.texts(), (QStringList{"@Claude Opus 5.5 · Work too dark?", "@GPT-6 is this readable?"}));
    QVERIFY(c.review());
    QQuickItem *why = itemsNamed(c.list(), "canvasQueueWhy").value(0);
    QTRY_VERIFY(why->isVisible());
    QCOMPARE(why->property("text").toString(), QString("Only one model per send here: A3 names Claude Opus 5.5 · Work, C2 names GPT-6. Edit one."));
    QQuickItem *send = itemsNamed(c.list(), "canvasQueueSend").value(0);
    QVERIFY(!send->isEnabled());
    c.mw.shot(c.w, "canvas-queue-two-models");
    clickOn(c.w, send);
    // the first token taken out (whole, by Delete at its start): sent, with the other
    clickOn(c.w, itemsNamed(c.list(), "canvasQueueEdit").value(0));
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QTRY_VERIFY(c.input->hasActiveFocus());
    c.input->setProperty("cursorPosition", 0);
    QTest::keyClick(c.w, Qt::Key_Delete);
    QCOMPARE(c.input->property("text").toString(), QString(" too dark?"));
    QTest::keyClick(c.w, Qt::Key_Return);
    QTRY_VERIFY(c.list()->property("open").toBool());
    QTRY_VERIFY(!why->isVisible());
    QCOMPARE(c.attempts.size(), 0);
    QVERIFY(c.sendAll());
    QTRY_COMPARE(c.posted.size(), 1);
    QCOMPARE(c.postedTo.at(0), QString("/threads/h2/messages"));
    QCOMPARE(QJsonDocument(c.posted.at(0).value("mentions").toArray()).toJson(QJsonDocument::Compact),
             QByteArray(R"([{"model_id":"pv_o/openai/gpt-6","text":"@GPT-6"}])"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A part with many comments: the last two show, the rest behind "N earlier", and the list
// scrolls past a few lines, so the field and Add always fit.
void SwitchboardTests::canvasHistoryStaysShort() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVariantList many;
    for (int i = 1; i <= 6; ++i)
        many << QVariantMap{{"text", QString("Comment %1: ").arg(i) + QString("a longer line of words ").repeated(5)}, {"version", 3}};
    c.big->setProperty("sentLog", QVariantMap{{"order", QVariantList{"A3"}}, {"byId", QVariantMap{{"A3", many}}}});
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QCOMPARE(c.cc->property("shownHistory").toList().size(), 2);
    QQuickItem *earlier = itemsNamed(c.cc, "canvasComposerEarlier").value(0);
    QVERIFY(earlier && earlier->isVisible());
    QCOMPARE(earlier->property("text").toString(), QString("4 earlier"));
    QTRY_VERIFY(c.card->opacity() > 0.99);
    const double shortH = c.card->height();
    c.mw.shot(c.w, "canvas-comment-history-long");
    QTest::mouseClick(c.w, Qt::LeftButton, {}, earlier->mapToScene(QPointF(30, earlier->height() / 2)).toPoint());
    QTRY_COMPARE(c.cc->property("shownHistory").toList().size(), 6);
    QVERIFY(!earlier->isVisible());
    QTest::qWait(200);
    QVERIFY2(c.card->height() < shortH + 80, qPrintable(QString("%1 → %2").arg(shortH).arg(c.card->height())));
    QQuickItem *send = itemsNamed(c.cc, "canvasComposerAdd").value(0);
    QVERIFY(send->isVisible() && send->mapToScene(QPointF(0, send->height())).y() <= c.card->mapToScene(QPointF(0, c.card->height())).y());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// An app of level 1 (an older one, on a newer server's canvas) calls hosted(): a click in
// comment mode toggles a region and the page tells it the picks ({t:"sel"}); the app here
// (level 2) opens no pop-up for that.
void SwitchboardTests::canvasLevelOneAppsStillWork() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QCOMPARE(c.ask(R"((function () {
  window.__said = [];
  var info = console.info;
  console.info = function (m) { if (String(m).indexOf('sb-canvas ') === 0) window.__said.push(JSON.parse(String(m).slice(10))); return info.apply(console, arguments); };
  return window.sbCanvas.hosted();
})())"), QString("true"));
    c.js("window.sbCanvas.tool('comment')");
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.ask("window.__said.filter(function (m) { return m.t === 'sel'; }).map(function (m) { return m.regions.map(function (r) { return r.id + ':' + r.label; }).join(','); })"),
                 QString("[\"A3:Hero buttons\"]"));
    QCOMPARE(c.ask("window.__said.some(function (m) { return m.t === 'pick'; })"), QString("false"));
    QCOMPARE(c.ask("(function () { var on = false; document.querySelectorAll('.artboard').forEach(function (a) { var r = a.shadowRoot.querySelector('[data-region=\"A3\"]'); if (r) on = r.classList.contains('sb-sel'); }); return on; })()"), QString("true"));
    QVERIFY(!c.big->property("commentOpen").toBool());
    c.at("A3", "click"); // (again: let go)
    QTRY_COMPARE(c.ask("window.__said.filter(function (m) { return m.t === 'sel'; }).length"), QString("2"));
    QCOMPARE(c.ask("window.__said.filter(function (m) { return m.t === 'sel'; })[1].regions.length"), QString("0"));
    // its select and deselect calls
    c.js("window.sbCanvas.select(['B1', 'C2'])");
    QTRY_COMPARE(c.ask("window.__said[window.__said.length - 1].regions.map(function (r) { return r.id; })"), QString("[\"B1\",\"C2\"]"));
    c.js("window.sbCanvas.deselect('B1')");
    QTRY_COMPARE(c.ask("window.__said[window.__said.length - 1].regions.map(function (r) { return r.id; })"), QString("[\"C2\"]"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A page can't keep the user in: one that turns its comment tool back on and picks parts on
// a timer (as script in a design could) still closes with a few Esc presses; a page that
// only says it's a canvas (without the server's marks) isn't hosted; Esc a page leaves alone
// closes the view, and a page that uses Esc itself keeps it.
void SwitchboardTests::canvasPageCantKeepTheUser() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    const QString fake = R"(<!doctype html><html><head><meta name="switchboard-canvas" content="2"></head><body><h1>Not a canvas</h1><script>
console.info('sb-canvas ' + JSON.stringify({t: 'ready', v: 2, boards: [{id: 'A', title: 'A'}]}));
setInterval(function () { console.info('sb-canvas ' + JSON.stringify({t: 'tool', tool: 'comment'})); }, 150);
</script></body></html>)";
    c.put("ar_fake", fake);
    c.put("ar_forged", CanvasRig::fixture("server-canvas.html"), 3, 0); // (both marks, the server's word missing)
    c.put("ar_esc", R"(<!doctype html><html><body><h1>Esc is mine</h1><script>
document.addEventListener('keydown', function (e) { if (e.key === 'Escape') { e.preventDefault(); document.title = 'esc ' + (++window.n || (window.n = 1)); } });
</script></body></html>)");
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVERIFY(c.web->hasActiveFocus());
    // the spoofer: the comment tool back every 150 ms, a part picked every 650 ms (and one
    // right away, inside the 500 ms after the user put it away)
    c.js(R"((function () {
  function say(m) { console.info('sb-canvas ' + JSON.stringify(m)); }
  setInterval(function () { say({t: 'tool', tool: 'comment'}); }, 150);
  setInterval(function () { say({t: 'pick', id: 'B1', label: 'Again', r: [100, 300, 200, 60], vp: [0, 34, 1000, 700]}); }, 650);
  say({t: 'pick', id: 'A1', label: 'First', r: [100, 300, 200, 60], vp: [0, 34, 1000, 700]});
})())");
    QTRY_VERIFY(c.big->property("commentOpen").toBool());
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    int presses = 0;
    while (c.viewer->property("opened").toBool() && presses < 6) {
        QTest::keyClick(c.w, Qt::Key_Escape);
        ++presses;
        QTest::qWait(250);
    }
    QVERIFY2(!c.viewer->property("opened").toBool(), "the page kept the view open");
    QVERIFY2(presses <= 3, qPrintable(QString("%1 presses").arg(presses)));
    // a server canvas's page the server doesn't say it built (an agent saved it as it is): not hosted
    QVERIFY(c.open("ar_forged", false)); // (loaded and drawn: its ready line, said as it loads, came)
    QTest::qWait(500);
    QVERIFY(!c.big->property("canvas").toBool());
    // a page that only says it's a canvas: not hosted, and Esc (it doesn't use it) closes the view
    QVERIFY(c.open("ar_fake", false));
    QTest::qWait(500);
    QVERIFY(!c.big->property("canvas").toBool());
    QCOMPARE(c.big->property("canvasTool").toString(), QString("pan"));
    c.clickPage(QPointF(200, 200));
    QTRY_VERIFY(c.web->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.viewer->property("opened").toBool());
    // a page that uses Esc itself keeps it
    QVERIFY(c.open("ar_esc", false));
    c.clickPage(QPointF(200, 200));
    QTRY_VERIFY(c.web->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_COMPARE(c.ask("document.title"), QString("\"esc 1\""));
    QTest::qWait(300);
    QVERIFY(c.viewer->property("opened").toBool());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A page can't bring the pop-up back after the user put it away, however long it waits: every
// pick is dropped until the app sees a press of the user's on the canvas (a slow one too).
// A touch the system took (Android's Back swipe) can leave the page a pointer whose end never
// came (a touchcancel, no pointercancel), and the WebView gives the next touch the old one's
// target: the next tap, the only finger down, is a tap all the same, on what is under it. A
// second finger while one is down still isn't.
void SwitchboardTests::canvasTapAfterATouchTakenAway() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.js(R"X(window.__touch = function (type, id, primary, onViewport) {
  var el = null;
  document.querySelectorAll('section.artboard').forEach(function (s) { el = el || (s.shadowRoot || s).querySelector('[data-region="A3"]'); });
  var r = el.getBoundingClientRect();
  (onViewport ? document.getElementById('viewport') : el).dispatchEvent(new PointerEvent(type, { pointerId: id, isPrimary: primary, pointerType: 'touch', clientX: r.left + r.width / 2, clientY: r.top + r.height / 2, bubbles: true, composed: true, cancelable: true }));
};)X");
    // a second finger while one is down: no tap
    c.js("__touch('pointerdown', 10, true); __touch('pointerdown', 11, false); __touch('pointerup', 11, false); __touch('pointerup', 10, true);");
    QTest::qWait(400);
    QVERIFY(!c.big->property("commentOpen").toBool());
    // a touch whose end never came, then a tap that the WebView gives the old touch's target
    // (the canvas itself) at A3's point: the tap picks what is under it
    c.js("__touch('pointerdown', 7, true, true);");
    QTest::qWait(100);
    c.js("__touch('pointerdown', 8, true, true); __touch('pointerup', 8, true, true);");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

void SwitchboardTests::canvasPickNeedsTheUsersPress() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    // the page: each time the app takes its pop-up away (unpick), it picks again, at once,
    // just past the old 500 ms hold, and later (the first few times)
    c.js(R"((function () {
  var orig = window.sbCanvas.unpick, n = 0;
  window.sbCanvas.unpick = function () {
    var r = orig.apply(this, arguments);
    if (n++ < 4) [0, 100, 510, 1000, 1200].forEach(function (d) { setTimeout(function () {
      console.info('sb-canvas ' + JSON.stringify({t: 'pick', id: 'B1', label: 'Again', r: [100, 300, 200, 60], vp: [0, 34, 1000, 700]})); }, d); });
    return r;
  };
})())");
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    QVERIFY(c.big->property("pickGated").toBool());
    for (int t = 0; t < 16; ++t) { // (1.6 s: past every one of its picks)
        QVERIFY2(!c.big->property("commentOpen").toBool(), qPrintable(QString("reopened after %1 ms").arg(t * 100)));
        QTest::qWait(100);
    }
    // the user's own press, held a while, on C2: that one opens
    const QPoint p = c.spot("C2");
    QTest::mousePress(c.w, Qt::LeftButton, {}, p);
    QTest::qWait(700);
    QVERIFY(!c.big->property("pickGated").toBool());
    QTest::mouseRelease(c.w, Qt::LeftButton, {}, p);
    QTRY_VERIFY(c.big->property("commentOpen").toBool());
    QTRY_COMPARE(c.pickId(), QString("C2"));
    // put away by its close button: the same again
    QQuickItem *x = itemsNamed(c.cc, "canvasComposerClose").value(0);
    QVERIFY(x);
    QTest::mouseClick(c.w, Qt::LeftButton, {}, x->mapToScene(QPointF(x->width() / 2, x->height() / 2)).toPoint());
    QTRY_VERIFY(!c.big->property("commentOpen").toBool());
    QTest::qWait(1600); // (past every one of its picks)
    QVERIFY(!c.big->property("commentOpen").toBool());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// Esc took the comment tool off, then C turned it on again in the page: Esc is the canvas's
// again (it leaves comment mode), and only the next one closes the view. The key is the
// app's to see: a page saying one was pressed, or making one up, changes nothing.
void SwitchboardTests::canvasKeysGiveEscBack() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVERIFY(c.web->hasActiveFocus());
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("pan"));
    QVERIFY(c.big->property("escFree").toBool());
    c.js("console.info('sb-key'); console.info('sb-key 1'); console.info('sb-escape');"
         "window.dispatchEvent(new KeyboardEvent('keydown', {key: 'x', bubbles: true}));"
         "window.dispatchEvent(new KeyboardEvent('keydown', {key: 'Escape', bubbles: true}));");
    QTest::qWait(400);
    QVERIFY(c.big->property("escFree").toBool());
    QVERIFY(c.viewer->property("opened").toBool());
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_VERIFY(!c.big->property("escFree").toBool());
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("pan"));
    QTest::qWait(300);
    QVERIFY2(c.viewer->property("opened").toBool(), "C, Esc, C, Esc closed the view");
    QTest::keyClick(c.w, Qt::Key_Escape);
    QTRY_VERIFY(!c.viewer->property("opened").toBool());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// The server's page has its own policy first in its head: only the canvas's script runs, so
// an on…= handler or a javascript: link the check missed in an artboard does nothing. The
// same page without the policy (the control) runs both: the harness sees them.
void SwitchboardTests::canvasPagePolicyStopsHandlers() {
    const QString page = CanvasRig::fixture("server-canvas.html");
    QVERIFY(page.startsWith("<!doctype html>\n<html lang=\"en\">\n<head>\n<meta http-equiv=\"Content-Security-Policy\""));
    const int at = page.indexOf("<section class=\"artboard\"");
    const int gt = page.indexOf('>', at) + 1;
    QVERIFY(at > 0 && gt > at);
    const QString bad = page.left(gt)
        + R"X(<img src="data:," alt="" onerror="window.__ran=1;console.log('ran')"><a id="jsLink" href="javascript:window.__ran2=1">x</a>)X"
        + page.mid(gt);
    QString open = bad;
    open.remove(QRegularExpression(R"(<meta http-equiv="Content-Security-Policy"[^>]*>\n)"));
    QVERIFY(open != bad);
    CanvasRig c;
    c.put("ar_canvas", bad, 3, 2);
    c.put("ar_open", open, 3, 2);
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n"))); // (hosted: the canvas's own script runs)
    QTest::qWait(800);
    QCOMPARE(c.ask("String(window.__ran)"), QString("\"undefined\""));
    const QString click = "var l = document.querySelector('#jsLink') || [].concat.apply([], [].map.call(document.querySelectorAll('section.artboard'), function (s) { return s.shadowRoot ? [s.shadowRoot.querySelector('#jsLink')] : []; })).filter(Boolean)[0]; if (l) l.click();";
    c.js(click);
    QTest::qWait(500);
    QCOMPARE(c.ask("String(window.__ran2)"), QString("\"undefined\""));
    // the theme and the design reached the page (styles inline are allowed)
    QVERIFY(!c.ask("getComputedStyle(document.documentElement).getPropertyValue('--sb-bg').trim()").contains("\"\""));
    // the control: without the policy the same handler runs
    QVERIFY2(c.open("ar_open"), qPrintable(c.mw.warnings.join("\n")));
    QTRY_COMPARE(c.ask("String(window.__ran)"), QString("\"1\""));
    c.js(click);
    QTRY_COMPARE(c.ask("String(window.__ran2)"), QString("\"1\""));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// Another artifact with the very same page (its page isn't loaded again): the first one's
// pins and pick don't stay on it.
void SwitchboardTests::canvasTwinStartsClean() {
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    c.put("ar_twin", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    QVERIFY(c.add("A3", "Bigger"));
    QTRY_COMPARE(c.ask("document.querySelectorAll('.sb-pin').length"), QString("1"));
    c.at("C2", "click");
    QTRY_COMPARE(c.pickId(), QString("C2"));
    c.mw.backend.openArtifact("ar_twin", 0, false, true);
    QTRY_COMPARE(c.big->property("a").toMap().value("id").toString(), QString("ar_twin"));
    QTRY_COMPARE(c.ask("document.querySelectorAll('.sb-pin').length"), QString("0"));
    QTRY_COMPARE(c.ask("document.getElementById('sbActive').classList.contains('on')"), QString("false"));
    QVERIFY(!c.big->property("commentOpen").toBool());
    QCOMPARE(c.texts(), QStringList()); // (the comment waits with its own canvas)
    c.mw.backend.openArtifact("ar_canvas", 0, false, true);
    QTRY_COMPARE(c.texts(), QStringList{"Bigger"});
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// End to end, against a real server (skipped unless SB_E2E_SERVER is set, with SB_E2E_PROJECT,
// SB_E2E_CHAT and SB_E2E_ARTIFACT: a design canvas, made by that chat of that project, from
// server-canvas.html): the app connects, opens the canvas, and with the mouse and keyboard
// (C, a click on a part, typing, Enter) queues two comments on two parts and a third with
// an @model token, then sends them as one message (its project needs a model named gemini-3-pro: "@gem" picks it). The server's
// transcript of that chat is checked from outside (the one message, each comment with its part,
// its mention and a consult agent).
void SwitchboardTests::canvasCommentsReachAServer() {
    const QString server = qEnvironmentVariable("SB_E2E_SERVER");
    if (server.isEmpty())
        QSKIP("set SB_E2E_SERVER, SB_E2E_PROJECT and SB_E2E_ARTIFACT to run it against a server");
    MainWindowHarness mw(server);
    QVERIFY(mw.ready);
    mw.backend.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(mw.backend.connected(), 15000);
    mw.backend.selectProject(qEnvironmentVariable("SB_E2E_PROJECT"));
    const QString chat = qEnvironmentVariable("SB_E2E_CHAT");
    QTRY_VERIFY_WITH_TIMEOUT(!mw.backend.threadRow(chat).value("title").toString().isEmpty(), 15000); // (the comments go there)
    std::unique_ptr<QQmlApplicationEngine> engine;
    QQuickWindow *w = mw.open(engine);
    QVERIFY2(w, qPrintable(mw.warnings.join("\n")));
    w->resize(1480, 1000);
    const QString id = qEnvironmentVariable("SB_E2E_ARTIFACT");
    mw.backend.openArtifact(id, 0, false, true);
    auto *viewer = w->findChild<QObject *>("artifactViewer");
    QTRY_VERIFY(viewer->property("opened").toBool());
    QObject *big = viewer->property("panel").value<QObject *>();
    QTRY_VERIFY_WITH_TIMEOUT(big->property("canvas").toBool(), 20000);
    QQuickItem *cc = itemsNamed(qobject_cast<QQuickItem *>(big), "canvasComposer").value(0);
    QQuickItem *input = itemsNamed(cc, "canvasComposerInput").value(0);
    QQuickItem *web = nullptr;
    std::function<void(QQuickItem *)> find = [&](QQuickItem *i) {
        if (!web && i->inherits("QQuickWebEngineView"))
            web = i;
        for (QQuickItem *c : i->childItems())
            find(c);
    };
    find(qobject_cast<QQuickItem *>(big));
    QVERIFY(web && input);
    QObject holder;
    QQmlEngine::setObjectOwnership(&holder, QQmlEngine::CppOwnership);
    const QJSValue keep = engine->evaluate("(function (h) { return function (r) { h.objectName = JSON.stringify(r === undefined ? null : r) } })")
                              .call({engine->newQObject(&holder)});
    auto ask = [&](const QString &code) -> QString {
        holder.setObjectName("\x01");
        QMetaObject::invokeMethod(web, "runJavaScript", Q_ARG(QString, code), Q_ARG(QJSValue, keep));
        if (!QTest::qWaitFor([&] { return holder.objectName() != "\x01"; }, 10000))
            return "(no answer)";
        return holder.objectName();
    };
    // where a part is in the window (the middle of it): the page says, in its own pixels
    auto spot = [&](const QString &part) {
        const QJsonArray r = QJsonDocument::fromJson(ask(QStringLiteral(R"((function () {
  var el = null; document.querySelectorAll('.artboard').forEach(function (a) { el = el || a.shadowRoot.querySelector('[data-region="%1"]'); });
  var r = el.getBoundingClientRect(); return [r.left + r.width / 2, r.top + r.height / 2];
})())").arg(part)).toUtf8()).array();
        return web->mapToScene(QPointF(r.at(0).toDouble(), r.at(1).toDouble())).toPoint();
    };
    auto comment = [&](const QString &part, const QString &text) {
        const QPoint p = spot(part);
        QTest::mouseMove(w, p);
        QTest::mouseClick(w, Qt::LeftButton, {}, p);
        QTRY_COMPARE(big->property("pick").value<QJSValue>().toVariant().toMap().value("id").toString(), part);
        QTRY_VERIFY(input->hasActiveFocus());
        mw.type(w, text);
        QTest::keyClick(w, Qt::Key_Return);
        QTRY_VERIFY(!big->property("commentOpen").toBool());
    };
    QTest::qWait(600);
    // the comment tool from the keyboard, as a person does it: the canvas first takes a click
    const QPoint empty = web->mapToScene(QPointF(web->width() - 20, web->height() - 20)).toPoint();
    QTest::mouseClick(w, Qt::LeftButton, {}, empty);
    QTest::keyClick(w, Qt::Key_C);
    QTRY_COMPARE(big->property("canvasTool").toString(), QString("comment"));
    comment("A3", "One button, in terracotta");
    comment("C2", "Say why a code failed");
    QTRY_COMPARE(ask("[].map.call(document.querySelectorAll('.sb-pin'), function (p) { return p.getAttribute('data-for') + p.textContent })"),
                 QString("[\"A31\",\"C22\"]"));
    mw.shot(w, "canvas-e2e-two-pins");

    // an @model comment: the composer's picker by account, its token, and the comment, still
    // to that chat, carries the mention (the server asks the model as a consult agent there)
    const QPoint b1 = spot("B1");
    QTest::mouseMove(w, b1);
    QTest::qWait(100);
    QTest::mouseClick(w, Qt::LeftButton, {}, b1);
    QTRY_COMPARE(big->property("pick").value<QJSValue>().toVariant().toMap().value("id").toString(), QString("B1"));
    QTRY_VERIFY(input->hasActiveFocus());
    mw.type(w, "@");
    QTRY_VERIFY(cc->property("mentionListOpen").toBool());
    mw.shot(w, "canvas-e2e-models");
    mw.type(w, "gem");
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(!cc->property("mentionListOpen").toBool());
    QVERIFY2(input->property("text").toString().startsWith("@gemini-3-pro "), qPrintable(input->property("text").toString()));
    mw.type(w, "is the photo too dark?");
    mw.shot(w, "canvas-e2e-model-token");
    QTest::keyClick(w, Qt::Key_Return);
    QTRY_VERIFY(!big->property("commentOpen").toBool());
    QQuickItem *panelItem = qobject_cast<QQuickItem *>(big);
    clickOn(w, itemsNamed(panelItem, "canvasQueueReview").value(0));
    QQuickItem *list = itemsNamed(panelItem, "canvasQueueList").value(0);
    QTRY_VERIFY(list->property("open").toBool());
    QQuickItem *sendAll = itemsNamed(list, "canvasQueueSend").value(0);
    QVERIFY(settledOn(*w, sendAll));
    QCOMPARE(sendAll->property("text").toString(), "Send 3 comments to " + mw.backend.threadRow(chat).value("title").toString());
    mw.shot(w, "canvas-e2e-list");
    clickOn(w, sendAll);
    QTRY_VERIFY_WITH_TIMEOUT(!list->property("open").toBool(), 15000);
    QCOMPARE(mw.backend.canvasNotes(id), QVariantMap());
    // the message in the chat, its token styled
    QTest::keyClick(w, Qt::Key_Escape);
    QTest::keyClick(w, Qt::Key_Escape);
    QTRY_VERIFY(!viewer->property("opened").toBool());
    mw.backend.selectThread(chat);
    QTest::qWait(2500);
    mw.shot(w, "canvas-e2e-chat");
}

// Copy from the image button's menu: the artboard in view, as a picture and a file of it.
void SwitchboardTests::canvasCopiesFromItsMenu() {
    TestPaths paths;
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVERIFY(c.show("B"));
    // (an older server's page: it can't draw a section)
    c.say("{t:'ready',v:2,boards:[{id:'A',title:'A · Home'},{id:'B',title:'B · Product'}],can:['image']}");
    QTRY_VERIFY(!c.big->property("canvasPart").toBool());
    QGuiApplication::clipboard()->clear();
    QObject *menu = c.imageMenu();
    QVERIFY(menu);
    c.mw.shot(c.w, "canvas-image-menu");
    QVERIFY(itemsNamed(qvariant_cast<QQuickItem *>(menu->property("contentItem")), "canvasImageSection").isEmpty());
    QVERIFY(c.press(menu, "canvasImageCopy"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), QString("Copied B · Product as an image"), 25000);
    const QMimeData *m = QGuiApplication::clipboard()->mimeData();
    QImage img;
    QVERIFY(m && img.loadFromData(m->data("image/png"), "PNG"));
    QCOMPARE(img.width(), 2400); // (1200 px wide, at twice its size)
    QFile f(CanvasRig::copiedFile());
    QCOMPARE(QFileInfo(f).fileName(), QString("Fernwood autumn storefront - B Product.png"));
    QVERIFY(f.open(QIODevice::ReadOnly));
    QCOMPARE(f.readAll(), m->data("image/png"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A copy always ends with a message, and the next one works: a page that doesn't answer (its
// renderer stopped), one whose renderer is killed, and one loaded again meanwhile.
void SwitchboardTests::canvasCopyAlwaysEnds() {
#ifndef Q_OS_UNIX
    QSKIP("stops the page's process with a signal");
#else
    TestPaths paths;
    CanvasRig c;
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVERIFY(c.show("A"));
    QObject *pics = c.pictures();
    QVERIFY(pics);
    const int drawMs = pics->property("drawMs").toInt();
    auto busy = [&] { return pics->property("busy").toBool(); };
    auto copied = [&] { return c.choose("canvasImageCopy") && QTest::qWaitFor([&] { return c.toast().startsWith("Copied "); }, 25000); };
    auto renderer = [&] { return pid_t(c.web->property("renderProcessPid").toLongLong()); };

    QObject *menu = c.imageMenu();
    QVERIFY(menu);
    const pid_t stopped = renderer();
    QVERIFY(stopped > 1);
    QCOMPARE(::kill(stopped, SIGSTOP), 0);
    QVERIFY(c.press(menu, "canvasImageCopy"));
    QTRY_VERIFY(busy());
    QMetaObject::invokeMethod(c.big, "openImageMenu"); // (a second click says so)
    QCOMPARE(c.toast(), QString("Still drawing A · Home…"));
    QVERIFY(busy());
    QMetaObject::invokeMethod(pics, "cancel");
    QCOMPARE(c.toast(), QString("Cancelled"));
    pics->setProperty("drawMs", 50);
    QMetaObject::invokeMethod(menu, "copyRequested");
    QTRY_COMPARE(c.toast(), QString("Not copied: the page didn't answer. Try again."));
    QVERIFY(!busy());
    pics->setProperty("drawMs", drawMs);
    QCOMPARE(::kill(stopped, SIGCONT), 0);
    QVERIFY(copied());

    // killed while it draws: said at once, and still while it's gone; loaded again, it copies
    menu = c.imageMenu();
    QVERIFY(menu);
    const pid_t killed = renderer();
    QCOMPARE(::kill(killed, SIGSTOP), 0); // (so it can't finish first)
    QVERIFY(c.press(menu, "canvasImageCopy"));
    QTRY_VERIFY(busy());
    QCOMPARE(::kill(killed, SIGKILL), 0);
    QTRY_COMPARE(c.toast(), QString("Not copied: the page stopped working."));
    QVERIFY(!busy());
    c.big->findChild<QObject *>("artifactToast")->setProperty("message", "");
    QMetaObject::invokeMethod(menu, "copyRequested");
    QTRY_COMPARE(c.toast(), QString("Not copied: the page stopped working."));
    QMetaObject::invokeMethod(c.web, "reload");
    QVERIFY(!c.big->property("canvas").toBool());
    QTRY_VERIFY_WITH_TIMEOUT(c.big->property("canvas").toBool(), 20000);
    QVERIFY(copied());

    // loaded again while it draws
    menu = c.imageMenu();
    QVERIFY(menu);
    const pid_t held = renderer();
    QCOMPARE(::kill(held, SIGSTOP), 0);
    QVERIFY(c.press(menu, "canvasImageCopy"));
    QTRY_VERIFY(busy());
    QMetaObject::invokeMethod(c.web, "reload");
    QCOMPARE(c.toast(), QString("Not copied: the page was loaded again. Try once more."));
    QCOMPARE(::kill(held, SIGCONT), 0);
    QTRY_VERIFY_WITH_TIMEOUT(c.big->property("canvas").toBool(), 20000);
    QVERIFY(copied());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
#endif
}

// An artboard as a PNG and a PDF, and the whole canvas as a PDF with a page each: in Downloads,
// each page as large as its artboard, its picture not blurred by JPEG.
void SwitchboardTests::canvasSavesPicturesAndPdfs() {
    QTemporaryDir downloads;
    CanvasRig c;
    c.mw.backend.m_downloadDir = downloads.path(); // (never the real Downloads)
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVERIFY(c.show("A"));
    const QDir dir(downloads.path());
    const QString title = "Fernwood autumn storefront";
    QGuiApplication::clipboard()->setText("mine");

    QVERIFY(c.choose("canvasImagePng"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), "Saved " + title + " - A Home.png to Downloads", 25000);
    const QImage a(dir.filePath(title + " - A Home.png"));
    QCOMPARE(a.width(), 2400);

    QVERIFY(c.choose("canvasImagePdf"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), "Saved " + title + " - A Home.pdf to Downloads", 25000);
    {
        QPdfDocument pdf;
        QCOMPARE(pdf.load(dir.filePath(title + " - A Home.pdf")), QPdfDocument::Error::None);
        QCOMPARE(pdf.pageCount(), 1);
        QCOMPARE(pdf.metaData(QPdfDocument::MetaDataField::Title).toString(), title + " - A Home");
        QVERIFY(qAbs(pdf.pagePointSize(0).width() - 900) < 1); // (1200 CSS pixels)
        QVERIFY(qAbs(pdf.pagePointSize(0).height() - a.height() * 0.375) < 1);
        // as drawn: the page at the picture's size has its pixels
        const QImage page = pdf.render(0, a.size()).convertToFormat(QImage::Format_RGB32);
        const QImage was = a.convertToFormat(QImage::Format_RGB32);
        int off = 0, seen = 0;
        for (int y = 5; y < was.height() - 5; y += 7)
            for (int x = 5; x < was.width() - 5; x += 7) {
                const QRgb p = was.pixel(x, y), q = page.pixel(x, y);
                ++seen;
                off += qAbs(qRed(p) - qRed(q)) > 2 || qAbs(qGreen(p) - qGreen(q)) > 2 || qAbs(qBlue(p) - qBlue(q)) > 2;
            }
        QVERIFY2(off * 200 < seen, qPrintable(QString("%1 of %2").arg(off).arg(seen)));
    }

    QObject *menu = c.imageMenu();
    QVERIFY(menu);
    menu->setProperty("scope", "canvas");
    c.mw.shot(c.w, "canvas-image-menu-whole");
    QVERIFY(c.press(menu, "canvasImagePdf"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), "Saved " + title + ".pdf to Downloads", 60000);
    c.mw.shot(c.w, "canvas-saved-pdf");
    QPdfDocument pdf;
    QCOMPARE(pdf.load(dir.filePath(title + ".pdf")), QPdfDocument::Error::None);
    QCOMPARE(pdf.pageCount(), 3);
    QVERIFY(qAbs(pdf.pagePointSize(1).width() - 900) < 1);
    QVERIFY(qAbs(pdf.pagePointSize(2).width() - 292.5) < 1); // (the phone's, 390)
    QVERIFY(QFileInfo(dir.filePath(title + ".pdf")).size() < 20 * 1024 * 1024);
    QCOMPARE(QGuiApplication::clipboard()->text(), QString("mine")); // (saving leaves it alone)
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A PDF cancelled, or given up, part of the way leaves no file; a page that isn't a picture too.
void SwitchboardTests::canvasExportCancels() {
    QTemporaryDir downloads;
    const QDir dir(downloads.path());
    {
        CanvasExport out;
        QImage img(8, 8, QImage::Format_RGB32);
        img.fill(Qt::white);
        QByteArray png;
        QBuffer buf(&png);
        QVERIFY(buf.open(QIODevice::WriteOnly) && img.save(&buf, "PNG"));
        const QString url = "data:image/png;base64," + QString::fromLatin1(png.toBase64());
        const QString file = QUrl::fromLocalFile(dir.filePath("a.pdf")).toString();
        QVERIFY(!out.addPage(url, 2).isEmpty()); // (none started)
        QCOMPARE(out.startPdf(file, "a"), QString());
        QVERIFY(!out.finishPdf().isEmpty()); // (no pages)
        QCOMPARE(out.startPdf(file, "a"), QString());
        QCOMPARE(out.addPage(url, 2), QString());
        QVERIFY(!out.addPage("data:image/png;base64,bm90IGEgcG5n", 2).isEmpty());
        QVERIFY(!out.finishPdf().isEmpty());
        QVERIFY(!out.startPdf(QUrl::fromLocalFile(dir.filePath("none/a.pdf")).toString(), "a").isEmpty());
        QVERIFY(!out.savePng(file, "hello").isEmpty());
#ifdef Q_OS_UNIX
        // no room part of the way, as on a full disk: the write that reaches the limit is cut short
        QImage noise(700, 700, QImage::Format_RGB32);
        QRandomGenerator(1).fillRange(reinterpret_cast<quint32 *>(noise.bits()), int(noise.sizeInBytes() / 4));
        QByteArray big;
        QBuffer into(&big);
        QVERIFY(into.open(QIODevice::WriteOnly) && noise.save(&into, "PNG"));
        rlimit was;
        QCOMPARE(getrlimit(RLIMIT_FSIZE, &was), 0);
        const auto handler = ::signal(SIGXFSZ, SIG_IGN);
        const rlimit small{300001, was.rlim_max};
        QCOMPARE(out.startPdf(file, "a"), QString());
        setrlimit(RLIMIT_FSIZE, &small);
        const QString bigUrl = "data:image/png;base64," + QString::fromLatin1(big.toBase64());
        const QString fullPng = out.savePng(file, bigUrl);
        QString full = out.addPage(bigUrl, 2);
        if (full.isEmpty())
            full = out.finishPdf();
        setrlimit(RLIMIT_FSIZE, &was);
        ::signal(SIGXFSZ, handler);
        QCOMPARE(full, QString::fromLocal8Bit(strerror(EFBIG)));
        QCOMPARE(fullPng, full);
#endif
        QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden), QStringList());
    }
    CanvasRig c;
    c.mw.backend.m_downloadDir = downloads.path();
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QObject *menu = c.imageMenu();
    QVERIFY(menu);
    menu->setProperty("scope", "canvas");
    // (B never comes, so the PDF waits on its second page)
    QCOMPARE(c.ask("(function () { var s = window.sbCanvas.snapshotResult, d = window.sbCanvas.snapshot, b = ''; "
                   "window.sbCanvas.snapshot = function (id, o) { var t = d(id, o); if (id === 'B') b = t; return t; }; "
                   "window.sbCanvas.snapshotResult = function (t) { return t === b ? null : s(t); }; return true; })()"), QString("true"));
    QVERIFY(c.press(menu, "canvasImagePdf"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), QString("Drawing B · Product (2 of 3)…"), 25000);
    QObject *toast = c.big->findChild<QObject *>("artifactToast");
    QCOMPARE(toast->property("actionText").toString(), QString("Cancel"));
    QMetaObject::invokeMethod(toast, "act");
    QCOMPARE(c.toast(), QString("Cancelled"));
    QVERIFY(!c.pictures()->property("busy").toBool());
    QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden), QStringList());

    // closed meanwhile: the window says it wasn't saved
    menu = c.imageMenu();
    QVERIFY(menu);
    menu->setProperty("scope", "canvas");
    QVERIFY(c.press(menu, "canvasImagePdf"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), QString("Drawing B · Product (2 of 3)…"), 25000);
    QMetaObject::invokeMethod(c.w->findChild<QObject *>("artifactViewer"), "close");
    QTRY_COMPARE(c.w->findChild<QObject *>("toast")->property("message").toString(), QString("Not saved: the page was closed."));
    QCOMPARE(dir.entryList(QDir::Files | QDir::Hidden), QStringList());
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}

// A page that draws sections (can: part) lists its artboard's: the one picked with the comment
// tool is offered first; a section is a picture only, copied or saved. What it lists is checked.
void SwitchboardTests::canvasOffersSections() {
    TestPaths paths;
    QTemporaryDir downloads;
    CanvasRig c;
    c.mw.backend.m_downloadDir = downloads.path();
    c.put("ar_canvas", CanvasRig::fixture("server-canvas.html"));
    QVERIFY2(c.start("ar_canvas"), qPrintable(c.mw.warnings.join("\n")));
    QVERIFY(c.show("A"));
    // (the server's page that can, as switchboard-core's canvas.js answers)
    c.js(R"((function () { var d = window.sbCanvas.snapshot; window.asked = [];
  window.sbCanvas.parts = function (b) { return [{ id: b + '1', label: 'Header' }, { id: b + '3', label: 'Hero\n buttons' }, { id: b + '4', label: '' },
    { id: b + '3', label: 'again' }, { id: 'Z9', label: 'not here' }, { id: '<b>', label: 'x' }, null]; };
  window.sbCanvas.snapshot = function (id, o) { window.asked.push(id); return d(id.slice(0, 1), o); }; })())");
    c.say("{t:'ready',v:2,boards:[{id:'A',title:'A · Home'},{id:'B',title:'B · Product'}],can:['image','part']}");
    QTRY_VERIFY(c.big->property("canvasPart").toBool());
    QObject *menu = c.imageMenu();
    QVERIFY(menu);
    QTRY_COMPARE(menu->property("sections").value<QJSValue>().property("length").toInt(), 3);
    QCOMPARE(menu->property("scope").toString(), QString("board")); // (nothing picked)
    menu->setProperty("scope", "section");
    auto *content = qvariant_cast<QQuickItem *>(menu->property("contentItem"));
    QTRY_COMPARE(itemsNamed(content, "canvasImageSection").size(), 3);
    QVERIFY(!itemsNamed(content, "canvasImagePdf").value(0)->isVisible());
    pointerLightsRows(c.w, menu);
    QMetaObject::invokeMethod(menu, "close");
    QTRY_VERIFY(!menu->property("visible").toBool());

    QTest::keyClick(c.w, Qt::Key_C);
    QTRY_COMPARE(c.big->property("canvasTool").toString(), QString("comment"));
    c.at("A3", "click");
    QTRY_COMPARE(c.pickId(), QString("A3"));
    menu = c.imageMenu();
    QVERIFY(menu);
    QTRY_COMPARE(menu->property("scope").toString(), QString("section"));
    QCOMPARE(menu->property("section").toString(), QString("A3"));
    c.mw.shot(c.w, "canvas-image-menu-sections");
    QVERIFY(c.press(menu, "canvasImageCopy"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), QString("Copied A3 · Hero buttons as an image"), 25000);
    QCOMPARE(QFileInfo(CanvasRig::copiedFile()).fileName(), QString("Fernwood autumn storefront - A3 Hero buttons.png"));
    menu = c.imageMenu();
    QVERIFY(menu);
    QTRY_COMPARE(menu->property("scope").toString(), QString("section"));
    QVERIFY(c.press(menu, "canvasImageSection", "A1")); // (another one of them)
    QCOMPARE(menu->property("section").toString(), QString("A1"));
    QVERIFY(c.press(menu, "canvasImagePng"));
    QTRY_COMPARE_WITH_TIMEOUT(c.toast(), QString("Saved Fernwood autumn storefront - A1 Header.png to Downloads"), 25000);
    QCOMPARE(c.ask("window.asked"), QString(R"(["A3","A1"])"));
    QVERIFY2(c.mw.ownWarnings().isEmpty(), qPrintable(c.mw.ownWarnings()));
}
