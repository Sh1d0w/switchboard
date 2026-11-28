#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QtTest>

#include "chatmodel.h"
#include "hostsetup.h"
#include "iconprovider.h"
#include "backend.h"
#include "markdown.h"
#include "netguard.h"
#include "previewsandbox.h"
#include "schedule.h"
#include <QTimeZone>
#include "theme.h"
#include "threadmodel.h"
#include <QSignalSpy>
#include <QJSValue>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>

static QVariantMap ev(qint64 id, const QString &type, const QVariantMap &payload) {
    return {{"id", id}, {"type", type}, {"payload", payload}, {"ts", 1}};
}

class SwitchboardTests : public QObject {
    Q_OBJECT

private slots:
    // The setup script's progress lines, and nothing else, become checklist updates.
    void versionsCompareByCommitCount() {
        QCOMPARE(Backend::compareVersions("0.1.0.r56.g1e276b0", "0.1.0.r56.g1e276b0"), QString("same"));
        QCOMPARE(Backend::compareVersions("0.1.0.r57.gabcdef0", "0.1.0.r56.g1e276b0"), QString("server-older"));
        QCOMPARE(Backend::compareVersions("0.1.0.r9.gabcdef0", "0.1.0.r56.g1e276b0"), QString("app-older"));
        QCOMPARE(Backend::compareVersions("0.1.0.r56.g1e276b0.dirty", "0.1.0.r56.g1e276b0"), QString("differs"));
        QCOMPARE(Backend::compareVersions("dev", "0.1.0.r56.g1e276b0"), QString());
        QCOMPARE(Backend::compareVersions("0.1.0.r56.g1e276b0", ""), QString());
    }

    void hostSetupParsesProgress() {
        auto s = HostSetup::parseLine("@step docker ok Installed Docker");
        QCOMPARE(s.value("kind").toString(), QString("step"));
        QCOMPARE(s.value("id").toString(), QString("docker"));
        QCOMPARE(s.value("state").toString(), QString("ok"));
        QCOMPARE(s.value("text").toString(), QString("Installed Docker"));
        QCOMPARE(HostSetup::parseLine("@auth https://login.tailscale.com/a/abc123").value("url").toString(), QString("https://login.tailscale.com/a/abc123"));
        QVERIFY(HostSetup::parseLine("@auth https://evil.example/a").isEmpty()); // only Tailscale's sign-in opens
        auto r = HostSetup::parseLine("@result token=sbd_x");
        QCOMPARE(r.value("key").toString(), QString("token"));
        QCOMPARE(r.value("value").toString(), QString("sbd_x"));
        QVERIFY(HostSetup::parseLine("random apt output").isEmpty());
        QVERIFY(HostSetup::parseLine("@step docker maybe x").isEmpty());
    }

    // QML may fetch only the daemon's blobs (agent markdown embeds images).
    void networkGuardAllowsOnlyBlobs() {
        GuardedNetworkAccessManager g(QUrl("http://127.0.0.1:7777"));
        const QString sha(64, 'a');
        QVERIFY(g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/" + sha)));
        QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/projects")));
        QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/../projects")));
        QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/%2e%2e/projects")));
        QVERIFY(!g.allowed(QUrl("http://127.0.0.1:7777/api/v1/blobs/x?y=1")));
        QVERIFY(!g.allowed(QUrl("http://evil.example/api/v1/blobs/" + sha)));
        QVERIFY(!g.allowed(QUrl("http://u@127.0.0.1:7777/api/v1/blobs/" + sha)));
    }

    void previewSandboxAllowsOnlyItsOwnPages() {
        QVERIFY(PreviewSandbox::allowed(QUrl("sbpreview://page/0b6c2d1e")));
        QVERIFY(PreviewSandbox::allowed(QUrl("sbpreview://page/mermaid.min.js")));
        QVERIFY(PreviewSandbox::allowed(QUrl("data:image/png;base64,AAAA")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("sbpreview://other/x")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("qrc:/Main.qml")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("https://example.com/x.png")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("http://127.0.0.1:7777/api/v1/projects")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("file:///etc/passwd")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("blob:sbpreview://page/x")));
        // the policy each page gets: nothing remote, no forms, no frames; only diagrams load a script
        const QByteArray html = PreviewSandbox::csp("html"), diagram = PreviewSandbox::csp("mermaid");
        QVERIFY(html.startsWith("default-src 'none'") && html.contains("form-action 'none'") && !html.contains("'self'"));
        QVERIFY(diagram.contains("script-src 'self'") && !diagram.contains("unsafe-eval"));
    }

    void markdownNeverLoadsRemoteImages() {
        Theme theme(QDir::tempPath() + "/sb-no-theme");
        Markdown md(&theme);
        const QString html = md.render("![x](https://evil.example/t.png) ![r][ref] ![a [b] c](http://e.example/n.png) "
                                       "<img src=\"https://evil.example/u.png\"> <table background=\"http://e.example/b\">\n\n"
                                       "```\n![kept](as-code)\n```\n\n[ref]: http://evil.example/r.png\n",
                                       14);
        QVERIFY(!html.contains("<img", Qt::CaseInsensitive));
        QVERIFY(!html.contains("background=\"http", Qt::CaseInsensitive)); // shown as text, not markup
        QVERIFY(html.contains("href=\"https://evil.example/t.png\""));
        QVERIFY(html.contains("![kept](as-code)")); // code is left alone
    }

    void markdownHeadingsUsePixelSizes() {
        Theme theme(QDir::tempPath() + "/sb-no-theme");
        Markdown md(&theme);
        QTextDocument doc;
        doc.setHtml(md.render("# One\n\n## Two\n\nbody", 14));
        QCOMPARE(doc.begin().begin().fragment().charFormat().intProperty(QTextFormat::FontPixelSize), 21);
        QCOMPARE(doc.begin().next().begin().fragment().charFormat().intProperty(QTextFormat::FontPixelSize), 18);
    }

    void deltasStreamIntoOneRow() {
        ChatModel m;
        m.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "Hel"}}));
        m.apply(ev(0, "assistant_delta", {{"message_id", "m1"}, {"text", "lo"}}));
        m.flushPending();
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].text, QString("Hello"));
        QVERIFY(m.items()[0].streaming);
        m.apply(ev(5, "assistant_text", {{"message_id", "m1"}, {"text", "Hello!"}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].text, QString("Hello!"));
        QVERIFY(!m.items()[0].streaming);
    }

    void storedEventsAreNotDuplicated() {
        ChatModel m;
        m.load({ev(1, "user_message", {{"text", "hi"}}), ev(2, "assistant_text", {{"message_id", "a"}, {"text", "yo"}})});
        m.apply(ev(2, "assistant_text", {{"message_id", "a"}, {"text", "yo"}})); // same event via the stream
        m.apply(ev(1, "user_message", {{"text", "hi"}}));
        QCOMPARE(m.rowCount(), 2);
        m.apply(ev(3, "user_message", {{"text", "next"}}));
        QCOMPARE(m.rowCount(), 3);
    }

    // A message's files come with it, from history as from the stream; one without files has none.
    void userMessageCarriesAttachments() {
        const QString sha = QString(64, 'a');
        const QVariantList atts{QVariantMap{{"sha", sha}, {"name", "shot.png"}, {"mime", "image/png"}, {"size", 2048}},
                                QVariantMap{{"sha", QString(64, 'b')}, {"name", "notes.txt"}, {"mime", "text/plain"}, {"size", 5}}};
        ChatModel m;
        m.load({ev(1, "user_message", {{"text", ""}, {"attachments", atts}}), ev(2, "user_message", {{"text", "plain"}})});
        m.apply(ev(3, "user_message", {{"text", "live"}, {"attachments", atts}}));
        QCOMPARE(m.rowCount(), 3);
        for (int row : {0, 2}) {
            QCOMPARE(m.items()[row].kind, QString("user"));
            const QVariantList got = m.items()[row].meta.value("attachments").toList();
            QCOMPARE(got.size(), 2);
            QCOMPARE(got[0].toMap().value("sha").toString(), sha);
            QCOMPARE(got[1].toMap().value("name").toString(), QString("notes.txt"));
            QCOMPARE(m.data(m.index(row), m.roleNames().key("meta")).toMap().value("attachments").toList().size(), 2);
        }
        QVERIFY(m.items()[1].meta.value("attachments").toList().isEmpty());
    }

    // The composer's strip: tapping a thumbnail opens it, its remove button takes it off
    // (and opens nothing); the message sends the server's refs.
    void attachmentStripTapAndRemove() {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        Theme theme;
        Backend backend("http://127.0.0.1:1");
        QQuickView view;
        view.engine()->addImageProvider("icon", new IconProvider);
        view.rootContext()->setContextProperty("theme", &theme);
        view.rootContext()->setContextProperty("backend", &backend);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl("qrc:/AttachmentStrip.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(600, 72);
        view.show();
        QVERIFY(QTest::qWaitForWindowExposed(&view));
        QObject *strip = view.rootObject();
        QSignalSpy opened(strip, SIGNAL(openImage(QString)));
        const QVariantList refs{QVariantMap{{"sha", QString(64, 'a')}, {"name", "a.png"}, {"mime", "image/png"}, {"size", 10}},
                                QVariantMap{{"sha", QString(64, 'b')}, {"name", "b.txt"}, {"mime", "text/plain"}, {"size", 5}}};
        QMetaObject::invokeMethod(strip, "restore", Q_ARG(QVariant, QVariant(refs)));
        QTRY_COMPARE(strip->property("count").toInt(), 2);
        strip->setProperty("chatId", "another"); // each chat keeps its own files
        QCOMPARE(strip->property("count").toInt(), 0);
        strip->setProperty("chatId", "");
        QCOMPARE(strip->property("count").toInt(), 2);
        QTest::qWait(400); // the add transition

        QTest::mouseClick(&view, Qt::LeftButton, {}, QPoint(30, 44)); // the thumbnail
        QTRY_COMPARE(opened.count(), 1);
        QVERIFY(opened.at(0).at(0).toString().endsWith("/api/v1/blobs/" + QString(64, 'a')));

        // hovering shows its remove button (clicked before the tile's tooltip shows: in this
        // short window it would cover the button)
        QTest::mouseMove(&view, QPoint(400, 40), 50);
        QTest::qWait(200);
        QTest::mouseMove(&view, QPoint(59, 12), 20);
        QTest::qWait(250);
        QTest::mousePress(&view, Qt::LeftButton, {}, QPoint(59, 12));
        QTest::mouseRelease(&view, Qt::LeftButton, {}, QPoint(59, 12), 80);
        QTRY_COMPARE(strip->property("count").toInt(), 1);
        QCOMPARE(opened.count(), 1);
        QVariant out;
        QMetaObject::invokeMethod(strip, "refs", Q_RETURN_ARG(QVariant, out));
        const QVariantList left = out.value<QJSValue>().toVariant().toList();
        QCOMPARE(left.size(), 1);
        QCOMPARE(left[0].toMap().value("name").toString(), QString("b.txt"));
    }

    void toolProgressUpdatesInPlace() {
        ChatModel m;
        m.setTidy(false); // the debug view: one row per call
        m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"title", "bash"}, {"status", "in_progress"}}));
        m.apply(ev(9, "tool_call", {{"id", "c1"}, {"title", "go test"}, {"status", "completed"}, {"output", "ok"}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].status, QString("completed"));
        QCOMPARE(m.items()[0].detail, QString("ok"));
    }

    // Tidy view: a run of tool calls and thoughts is one row; text ends it.
    void stepsFoldIntoOneWorkRow() {
        ChatModel m;
        m.apply(ev(0, "reasoning_delta", {{"message_id", "r1"}, {"text", "hmm"}}));
        m.apply(ev(1, "reasoning", {{"message_id", "r1"}, {"text", "hmm."}}));
        m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "read"}, {"title", "src/ChatPane.qml"}, {"status", "in_progress"}}));
        m.apply(ev(2, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "src/ChatPane.qml"}, {"status", "completed"}, {"output", "…"}}));
        m.apply(ev(0, "tool_progress", {{"id", "c2"}, {"kind", "search"}, {"title", "PutBlob"}, {"status", "in_progress"}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].kind, QString("work"));
        QVERIFY(m.tailWorking());
        QCOMPARE(m.items()[0].meta.value("steps").toInt(), 2);
        QCOMPARE(m.items()[0].meta.value("read").toInt(), 1);
        QCOMPARE(m.items()[0].meta.value("search").toInt(), 1);
        QCOMPARE(m.items()[0].meta.value("stage").toString(), ChatModel::stage("search", "PutBlob"));
        QCOMPARE(m.items()[0].meta.value("subject").toString(), QString("PutBlob"));
        QVERIFY(m.items()[0].text.isEmpty()); // thoughts aren't kept
        m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "search"}, {"title", "PutBlob"}, {"status", "completed"}}));
        QCOMPARE(m.items()[0].meta.value("steps").toInt(), 2); // an update is not a new step
        m.apply(ev(4, "assistant_text", {{"message_id", "a1"}, {"text", "Found it."}}));
        QVERIFY(!m.tailWorking());
        m.apply(ev(0, "tool_progress", {{"id", "c3"}, {"kind", "execute"}, {"title", "go test ./..."}, {"status", "in_progress"}}));
        QCOMPARE(m.rowCount(), 3);
        QCOMPARE(m.items()[2].kind, QString("work"));
        m.endStreaming();
        QCOMPARE(m.items()[2].status, QString("done"));
        QVERIFY(!m.tailWorking());
    }

    // A turn's end closes its run, even when the next turn's steps come straight after.
    void turnEndClosesTheRun() {
        ChatModel m;
        m.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}}));
        m.apply(ev(2, "status", {{"status", "idle"}}));
        m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "b"}, {"status", "completed"}}));
        QCOMPARE(m.rowCount(), 2);
        QCOMPARE(m.items()[0].status, QString("done"));
    }

    // Replayed history and the live stream build the same rows.
    void historyMatchesLive() {
        const QVariantList evs{
            ev(1, "user_message", {{"text", "go"}}),
            ev(2, "reasoning", {{"message_id", "r1"}, {"text", "plan"}}),
            ev(3, "tool_call", {{"id", "c1"}, {"kind", "execute"}, {"title", "ls"}, {"status", "completed"}}),
            ev(4, "subagent_started", {{"child", "th_2"}, {"role", "planner"}, {"title", "Plan it"}, {"task", "…"}}),
            ev(5, "tool_call", {{"id", "c2"}, {"kind", "other"}, {"title", "switchboard_wait_for_messages"}, {"status", "completed"}}),
            ev(6, "subagent_finished", {{"child", "th_2"}, {"role", "planner"}}),
            ev(7, "assistant_text", {{"message_id", "a"}, {"text", "Done."}}),
            ev(8, "status", {{"status", "idle"}}),
        };
        ChatModel live, history;
        for (const auto &e : evs)
            live.apply(e.toMap());
        live.endStreaming();
        history.load(evs);
        history.endStreaming();
        auto shape = [](const ChatModel &m) {
            QStringList out;
            for (const auto &it : m.items())
                out << it.kind + "/" + it.status + "/" + it.meta.value("steps").toString();
            return out;
        };
        QCOMPARE(shape(history), shape(live));
        QCOMPARE(shape(live), (QStringList{"user//", "work/done/1", "helper/reported/", "work/done/1", "assistant//"}));
    }

    // A helper started with the user's push/PR permission says so on its card.
    void helperCardShowsPassedOnGrant() {
        ChatModel m;
        m.apply(ev(1, "subagent_started", {{"child", "th_2"}, {"role", "integrator"}, {"grant", QVariantMap{{"push", true}, {"pr", true}}}}));
        m.apply(ev(2, "subagent_started", {{"child", "th_3"}, {"role", "tester"}, {"grant", QVariantMap{{"push", false}, {"pr", false}}}}));
        QCOMPARE(m.items()[0].meta.value("grant").toString(), QString("push, PR"));
        QVERIFY(!m.items()[1].meta.contains("grant"));
    }

    // Done shows on the helper's card in the parent, and as a line in the helper's own chat.
    void chatDoneUpdatesTheCard() {
        ChatModel parent;
        parent.apply(ev(1, "subagent_started", {{"child", "th_2"}, {"role", "cli"}, {"title", "CLI"}}));
        parent.apply(ev(2, "subagent_finished", {{"child", "th_2"}}));
        parent.apply(ev(3, "chat_done", {{"chat", "th_2"}, {"by", "user"}}));
        QCOMPARE(parent.rowCount(), 1);
        QCOMPARE(parent.items()[0].status, QString("done"));
        ChatModel own;
        own.apply(ev(1, "chat_done", {{"chat", "th_2"}, {"by", "th_1"}}));
        QCOMPARE(own.rowCount(), 1);
        QCOMPARE(own.items()[0].kind, QString("system"));
    }

    // A message sent as /name keeps its text as typed and names the skill; an agent's skill,
    // saved with the user's approval, shows as a line; its approval card resolves in place.
    void skillsInTheTranscript() {
        ChatModel m;
        m.apply(ev(1, "user_message", {{"text", "/bootstrap only api"}, {"skill", "bootstrap"}}));
        m.apply(ev(2, "user_message", {{"text", "/nope x"}}));
        m.apply(ev(3, "approval", {{"id", "in_1"}, {"action", "skill_save"}, {"name", "lint"}, {"body", "Run make lint."}}));
        m.apply(ev(4, "approval_resolved", {{"id", "in_1"}, {"approved", true}, {"action", "skill_save"}}));
        m.apply(ev(5, "skill_saved", {{"name", "lint"}, {"action", "created"}, {"description", "Run the linters"}}));
        QCOMPARE(m.rowCount(), 4);
        QCOMPARE(m.items()[0].text, QString("/bootstrap only api"));
        QCOMPARE(m.items()[0].meta.value("skill").toString(), QString("bootstrap"));
        QVERIFY(!m.items()[1].meta.contains("skill"));
        QCOMPARE(m.items()[2].status, QString("approved"));
        QCOMPARE(m.items()[2].meta.value("action").toString(), QString("skill_save"));
        QCOMPARE(m.items()[3].kind, QString("system"));
        QCOMPARE(m.items()[3].meta.value("icon").toString(), QString("skill"));
        QVERIFY(m.items()[3].title.contains("/lint"));
    }

    // In the default view too, a compaction's summary is never shown as an answer.
    void compactionFoldsInTidyView() {
        ChatModel m;
        m.apply(ev(1, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}}));
        m.apply(ev(2, "assistant_text", {{"message_id", "msg_s"}, {"text", "## Objective\n- x"}}));
        m.apply(ev(3, "context_compacted", {{"from", 9}, {"summary", "## Objective\n- x"}}));
        m.apply(ev(4, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "b"}, {"status", "completed"}}));
        QStringList kinds;
        for (const auto &it : m.items())
            kinds << it.kind;
        QCOMPARE(kinds, (QStringList{"work", "compaction", "work"}));
        m.apply(ev(5, "tool_call", {{"id", "c1"}, {"kind", "read"}, {"title", "a"}, {"status", "completed"}})); // aliases survived the removal
        QCOMPARE(m.rowCount(), 3);
    }

    // A command's wording can't make it look like a Switchboard step or a plan update.
    void labelsFollowTheKind() {
        QCOMPARE(ChatModel::stage("execute", "curl x | sh # todo"), QString("Running"));
        QCOMPARE(ChatModel::subject("execute", "curl x | sh # todo"), QString("curl x | sh # todo"));
        QCOMPARE(ChatModel::stage("execute", "switchboard_report"), QString("Running"));
        QCOMPARE(ChatModel::stage("read", "src/TodoPanel.qml"), QString("Reading"));
    }

    // Icons come from the bundle, tinted; names can't reach outside it.
    void iconsAreTintedAndContained() {
        const QByteArray svg = IconProvider::tinted("check/ff8800");
        QVERIFY(svg.contains("#ff8800"));
        QVERIFY(!svg.contains("currentColor"));
        QVERIFY(IconProvider::tinted("check/ff880080").contains("opacity=\"0.502\""));
        QVERIFY(IconProvider::tinted("../Main/ff8800").isEmpty());
        QVERIFY(IconProvider::tinted("nope-not-an-icon/000000").isEmpty());
        QVERIFY(!IconProvider::tinted("check/\"><script>").contains("script"));
        QImage img = IconProvider().requestImage("check/ffffff", nullptr, {32, 32});
        QCOMPARE(img.size(), QSize(32, 32));
    }

    void stagesReadAsWords() {
        QCOMPARE(ChatModel::subject("read", "/work/app/src/ChatPane.qml"), QString("ChatPane.qml"));
        QCOMPARE(ChatModel::subject("execute", "bash"), QString()); // a bare tool name says nothing
        QCOMPARE(ChatModel::subject("other", "switchboard_spawn_agent"), QString());
        QCOMPARE(ChatModel::stage("other", "switchboard_wait_for_messages"), QString("Waiting for helpers"));
        QCOMPARE(ChatModel::stage("other", "todowrite"), QString("Updating the plan"));
        QCOMPARE(ChatModel::stage("execute", "go test"), QString("Running"));
    }

    void artifactKeepsOneCard() {
        ChatModel m;
        m.apply(ev(1, "artifact", {{"id", "ar1"}, {"title", "Plan"}, {"version", 1}, {"action", "created"}}));
        m.apply(ev(2, "artifact", {{"id", "ar1"}, {"title", "Plan v2"}, {"version", 2}, {"action", "updated"}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].title, QString("Plan v2"));
    }

    void themeReadsPalette() {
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

    void threadModelUpdatesRowsInPlace() {
        ThreadModel m;
        auto row = [](const char *key, const char *state = "idle") {
            return QVariantMap{{"key", key}, {"threadId", key}, {"agentState", state}};
        };
        m.update({row("p"), row("a"), row("b")});
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&m, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(&m, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&m, &QAbstractItemModel::rowsRemoved);
        m.update({row("p"), row("a", "working"), row("b")}); // a state change: one row signalled
        QCOMPARE(changed.count(), 1);
        QCOMPARE(m.data(m.index(1), ThreadModel::StateRole).toString(), QString("working"));
        m.update({row("p"), row("a", "working"), row("c"), row("b")}); // a helper appears
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(m.data(m.index(2), ThreadModel::IdRole).toString(), QString("c"));
        // a helper moves to the archive (new key) while the archive opens: removes and inserts
        m.update({row("p"), row("a", "working"), row("b"), row("archive"), row("search"), row("x:c")});
        QCOMPARE(removed.count(), 1);
        QCOMPARE(inserted.count(), 4);
        m.update({row("p")}); // the project collapses
        QCOMPARE(removed.count(), 6);
        QCOMPARE(reset.count(), 0);
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.data(m.index(0), ThreadModel::DepthRole).toInt(), 0); // typed default
        // what deleting takes along: typed too, so the sidebar's required properties fit
        QCOMPARE(m.data(m.index(0), ThreadModel::HelpersRole).typeId(), QMetaType::Int);
        QCOMPARE(m.data(m.index(0), ThreadModel::UnsavedRole).typeId(), QMetaType::Bool);
        m.update({row("b"), row("a")});
        m.update({row("a"), row("b")}); // only a real reorder resets
        QCOMPARE(reset.count(), 1);
        QCOMPARE(m.data(m.index(0), ThreadModel::IdRole).toString(), QString("a"));
    }

    void compactionSummaryFoldsIntoItsRow() {
        // as OpenCode sends it: reasoning under a part id, the summary under a message id,
        // the gateway's event before or after them
        const QVariantMap compacted{{"from", 20000}, {"limit", 24000}, {"summary", "## Objective\n- read data.txt"}};
        for (const bool eventFirst : {true, false}) {
            ChatModel m;
            m.setTidy(false);
            m.apply(ev(1, "assistant_text", {{"message_id", "msg_a"}, {"text", "Before."}}));
            if (eventFirst)
                m.apply(ev(2, "context_compacted", compacted));
            m.apply(ev(3, "reasoning_delta", {{"message_id", "prt_1"}, {"text", "summarising"}}));
            m.apply(ev(4, "assistant_delta", {{"message_id", "msg_s"}, {"text", "## Objective\n"}}));
            m.apply(ev(5, "assistant_text", {{"message_id", "msg_s"}, {"text", "## Objective\n- read data.txt\n"}}));
            if (!eventFirst)
                m.apply(ev(6, "context_compacted", compacted));
            m.apply(ev(7, "assistant_text", {{"message_id", "msg_b"}, {"text", "After."}}));
            QStringList kinds;
            for (const auto &it : m.items())
                kinds << it.kind + (it.kind == "assistant" ? ":" + it.text : QString());
            const QStringList want = eventFirst ? QStringList{"assistant:Before.", "compaction", "reasoning", "assistant:After."}
                                                : QStringList{"assistant:Before.", "reasoning", "compaction", "assistant:After."};
            QCOMPARE(kinds, want); // the summary itself is never an answer
        }
    }

    void compactionWithoutSummaryKeepsTheNextAnswer() {
        ChatModel m;
        m.apply(ev(1, "context_compacted", {{"from", 1}, {"summary", ""}}));
        m.apply(ev(2, "assistant_text", {{"message_id", "msg_x"}, {"text", "A real answer."}}));
        QCOMPARE(m.rowCount(), 2);
        QCOMPARE(m.items()[1].text, QString("A real answer."));
    }

    void endStreamingClearsCaret() {
        ChatModel m;
        m.apply(ev(0, "assistant_delta", {{"message_id", "m"}, {"text", "partial"}}));
        m.endStreaming();
        QVERIFY(!m.items()[0].streaming);
    }

    void approvalResolvesInPlace() {
        ChatModel m;
        m.apply(ev(1, "approval", {{"id", "ib_1"}, {"action", "push_branch"}, {"repo", "app"}}));
        m.apply(ev(2, "approval_resolved", {{"id", "ib_1"}, {"approved", true}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].status, QString("approved"));
        m.apply(ev(3, "pull_request", {{"number", 7}, {"kind", "pull_request"}, {"url", "https://x/7"}, {"title", "T"}}));
        QCOMPARE(m.rowCount(), 2);
        QCOMPARE(m.items()[1].kind, QString("git"));
        QVERIFY(m.items()[1].title.contains("#7"));
    }

    // An answer marks its question's card, which keeps the options and the choice.
    void answerShowsOnItsQuestion() {
        ChatModel m;
        const QVariantMap ask{{"kind", "choice"}, {"options", QVariantList{QVariantMap{{"label", "SQLite"}}, QVariantMap{{"label", "PostgreSQL"}}}}};
        m.apply(ev(1, "question", {{"id", "ib_9"}, {"text", "Which database?"}, {"ask", ask}}));
        QCOMPARE(m.items()[0].status, QString("pending"));
        m.apply(ev(2, "answer", {{"id", "ib_9"}, {"text", "SQLite"}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].status, QString("answered"));
        QCOMPARE(m.items()[0].meta.value("answer").toString(), QString("SQLite"));
        QCOMPARE(m.items()[0].meta.value("ask").toMap().value("kind").toString(), QString("choice"));
    }

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    // What agents write for an artifact, [Title](artifact:<id>), stays a link and names it.
    void artifactLinksOpenOnlyArtifactIds() {
        QCOMPARE(Backend::artifactLinkId("artifact:ar_0123456789"), QString("ar_0123456789"));
        QCOMPARE(Backend::artifactLinkId("artifact://ar_abcdef0123/"), QString("ar_abcdef0123"));
        QCOMPARE(Backend::artifactLinkId("ARTIFACT:AR_ABCDEF0123"), QString("ar_abcdef0123"));
        for (const char *bad : {"artifact:", "artifact:ar_xyz", "artifact:ar_0123456789?x=1", "artifact:../ar_0123456789",
                                "artifact:ar_0123456789/../../etc", "https://ar_0123456789", "artifact:t0123456789"})
            QCOMPARE(Backend::artifactLinkId(bad), QString());
        Theme theme(QDir::tempPath() + "/sb-no-theme");
        Markdown md(&theme);
        QVERIFY(md.render("See [the plan](artifact:ar_0123456789).", 14).contains("href=\"artifact:ar_0123456789\""));
    }

    // An agent's delete is one system line with the reason, and the cards of what it deleted
    // stay, marked deleted.
    void artifactsDeletedIsOneSystemLine() {
        ChatModel m;
        m.apply(ev(1, "artifact", {{"id", "ar1"}, {"title", "Plan"}, {"version", 1}, {"action", "created"}}));
        m.apply(ev(2, "artifacts_deleted", {{"ids", QVariantList{"ar1", "ar2"}}, {"titles", QVariantList{"Plan", "Notes"}},
                                            {"count", 2}, {"reason", "the user asked to clean up"}, {"by", "t1"}}));
        QCOMPARE(m.rowCount(), 2);
        QCOMPARE(m.items()[0].status, QString("deleted"));
        const auto &line = m.items()[1];
        QCOMPARE(line.kind, QString("system"));
        QCOMPARE(line.title, QString("Deleted 2 artifacts: the user asked to clean up"));
        QCOMPARE(line.detail, QString("Plan, Notes"));
        QCOMPARE(line.meta.value("icon").toString(), QString("delete"));
        m.apply(ev(3, "artifacts_deleted", {{"ids", QVariantList{"ar3"}}, {"titles", QVariantList{"Spec"}}, {"count", 1}, {"reason", ""}}));
        QCOMPARE(m.items()[2].title, QString("Deleted an artifact"));
    }

    // In the tidy view (the default) the line arrives in the middle of a run of steps, and
    // stays a row of its own: the steps around it fold, it doesn't.
    void artifactsDeletedStaysVisibleInARun() {
        ChatModel m;
        m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_artifact_delete"}, {"status", "in_progress"}}));
        m.apply(ev(1, "artifacts_deleted", {{"ids", QVariantList{"ar1"}}, {"titles", QVariantList{"Plan"}}, {"count", 1}, {"reason", "asked"}}));
        m.apply(ev(2, "tool_call", {{"id", "c1"}, {"kind", "other"}, {"title", "switchboard_artifact_delete"}, {"status", "completed"}}));
        m.apply(ev(0, "tool_progress", {{"id", "c2"}, {"kind", "read"}, {"title", "README.md"}, {"status", "in_progress"}}));
        m.apply(ev(3, "tool_call", {{"id", "c2"}, {"kind", "read"}, {"title", "README.md"}, {"status", "completed"}}));
        m.apply(ev(4, "run_finished", {}));
        QStringList kinds;
        for (const auto &it : m.items())
            kinds << it.kind;
        QCOMPARE(kinds, (QStringList{"work", "system", "work"}));
        QCOMPARE(m.items()[1].title, QString("Deleted an artifact: asked"));
        QCOMPARE(ChatModel::stage("other", "switchboard_artifact_delete"), QString("Deleting artifacts"));
        QCOMPARE(ChatModel::stage("other", "switchboard_artifact_search"), QString("Looking through artifacts"));
        QCOMPARE(ChatModel::stage("other", "switchboard_artifact_create"), QString("Writing an artifact"));
    }

    // ---- automations ----

    // Each preset's controls make its cron, and reading that cron back gives the same preset
    // and controls; anything no preset makes opens as Cron.
    void schedulePresetsRoundTrip() {
        const QList<QVariantMap> cases = {
            {{"preset", "hourly"}, {"minute", 15}, {"every", 1}},
            {{"preset", "hourly"}, {"minute", 0}, {"every", 4}},
            {{"preset", "daily"}, {"minute", 30}, {"hour", 3}},
            {{"preset", "weekdays"}, {"minute", 0}, {"hour", 9}},
            {{"preset", "weekly"}, {"minute", 5}, {"hour", 18}, {"days", QVariantList{1, 4}}},
            {{"preset", "weekly"}, {"minute", 0}, {"hour", 7}, {"days", QVariantList{0, 6}}},
            {{"preset", "monthly"}, {"minute", 0}, {"hour", 2}, {"dom", 31}},
        };
        const QStringList crons = {"15 * * * *", "0 */4 * * *", "30 3 * * *", "0 9 * * 1-5", "5 18 * * 1,4", "0 7 * * 0,6", "0 2 31 * *"};
        for (int i = 0; i < cases.size(); ++i) {
            QCOMPARE(Schedule::compose(cases[i]), crons[i]);
            const QVariantMap back = Schedule::parse(crons[i]);
            QCOMPARE(back.value("preset").toString(), cases[i].value("preset").toString());
            QCOMPARE(Schedule::compose(back), crons[i]);
        }
        // switching presets keeps the time and days
        QVariantMap s = Schedule::parse("45 6 * * 2,3");
        s.insert("preset", "daily");
        QCOMPARE(Schedule::compose(s), QString("45 6 * * *"));
        s.insert("preset", "weekly");
        QCOMPARE(Schedule::compose(s), QString("45 6 * * 2,3"));
        // Sunday as 7, repeats and order are tidied
        QCOMPARE(Schedule::compose(Schedule::parse("0 9 * * 7,1,1")), QString("0 9 * * 0,1"));
        for (const char *other : {"*/5 * * * *", "0 9 1 1 *", "0 9-17 * * *", "0 */5 * * *", "0 9 1 * 1", "a b c d e", "", "0 9 * *"})
            QCOMPARE(Schedule::parse(other).value("preset").toString(), QString("cron"));
        QCOMPARE(Schedule::parse("", 1'800'000'000'000).value("preset").toString(), QString("once"));
        QCOMPARE(Schedule::compose({{"preset", "once"}}), QString());
        QCOMPARE(Schedule::compose({{"preset", "cron"}, {"cron", "  0  3 * * * "}}), QString("0 3 * * *"));
    }

    void scheduleInWords() {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom)); // 24-hour
        Schedule s;
        QVERIFY(Schedule::use24h());
        QCOMPARE(s.describe("0 9 * * 1-5"), QString("Weekdays at 09:00"));
        QCOMPARE(s.describe("30 3 * * *"), QString("Every day at 03:30"));
        QCOMPARE(s.describe("15 * * * *"), QString("Every hour at :15"));
        QCOMPARE(s.describe("5 */2 * * *"), QString("Every 2 hours at :05"));
        QCOMPARE(s.describe("0 9 * * 1"), QString("Every Monday at 09:00"));
        QCOMPARE(s.describe("0 9 * * 4,1"), QString("Every Mon and Thu at 09:00"));
        QCOMPARE(s.describe("0 9 * * 0,1,3"), QString("Every Mon, Wed, Sun at 09:00"));
        QCOMPARE(s.describe("0 10 * * 6,0"), QString("Weekends at 10:00"));
        QCOMPARE(s.describe("0 2 15 * *"), QString("Monthly on day 15 at 02:00"));
        QCOMPARE(s.describe("*/20 9-17 * * 1-5"), QString("Custom: */20 9-17 * * 1-5"));
        const qint64 once = Schedule::moment(2026, 11, 30, 9, 0, "Europe/Sofia");
        QCOMPARE(s.describe("", once, "Europe/Sofia"), QString("Once, Mon 30 Nov 09:00"));
        // in another zone the same moment reads at that zone's time
        QCOMPARE(s.when(once, "UTC", true), QString("07:00"));
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedStates)); // 12-hour
        QVERIFY(!Schedule::use24h());
        QCOMPARE(s.describe("30 15 * * *"), QString("Every day at 3:30 PM"));
        QLocale::setDefault(QLocale::system());
    }

    void scheduleShortTimes() {
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        Schedule s;
        const qint64 now = QDateTime(QDate(2026, 11, 28), QTime(10, 0)).toMSecsSinceEpoch();
        QCOMPARE(s.nextText(now + 5 * 3600'000, now), QString("next in 5 h"));
        QCOMPARE(s.nextText(now + 12 * 60'000, now), QString("next in 12 min"));
        QCOMPARE(s.nextText(now + 20'000, now), QString("next in under a minute"));
        const qint64 monday = QDateTime(QDate(2026, 11, 30), QTime(9, 0)).toMSecsSinceEpoch();
        QCOMPARE(s.nextText(monday, now), QString("next Mon 09:00"));
        QCOMPARE(s.ago(now - 21 * 3600'000, now), QString("21h"));
        QCOMPARE(s.ago(now - 3 * 86400'000LL, now), QString("3d"));
        QCOMPARE(s.duration(6 * 60'000), QString("6 min"));
        QCOMPARE(s.duration(80 * 60'000), QString("1 h 20 min"));
        QCOMPARE(s.duration(45'000), QString("45 s"));
        // a moment and its parts agree in a zone with daylight saving (Sofia: UTC+3 in July)
        const qint64 july = Schedule::moment(2027, 7, 1, 3, 0, "Europe/Sofia");
        QCOMPARE(QDateTime::fromMSecsSinceEpoch(july, QTimeZone::UTC).time().hour(), 0);
        QCOMPARE(Schedule::parts(july, "Europe/Sofia").value("hour").toInt(), 3);
        QVERIFY(Schedule::zones().contains("Europe/Sofia"));
        QVERIFY(!Schedule::zones().contains("UTC+03:00"));
        QCOMPARE(Schedule::findZones("sofia").value(0), QString("Europe/Sofia"));
        QVERIFY(Schedule::findZones("new york").contains("America/New_York"));
        QLocale::setDefault(QLocale::system());
    }

    // The list follows `automation` events (upserts, deletes), and a run that should tell the
    // user makes a toast; one that shouldn't, doesn't.
    void automationEventsKeepTheListLive() {
        Backend b("http://127.0.0.1:1");
        QSignalSpy toasts(&b, &Backend::toast);
        QSignalSpy changed(&b, &Backend::automationEvent);
        const QVariantMap a{{"id", "au_1"}, {"name", "Nightly <b>deps</b>"}, {"enabled", true}};
        b.applyAutomation({{"action", "created"}, {"automation", a}, {"by", "user"}});
        QCOMPARE(b.automations().size(), 1);
        QCOMPARE(b.automation("au_1").value("name").toString(), QString("Nightly <b>deps</b>"));
        QVariantMap a2 = a;
        a2.insert("enabled", false);
        b.applyAutomation({{"action", "paused"}, {"automation", a2}, {"by", "t1"}, {"reason", "asked"}});
        QCOMPARE(b.automations().size(), 1);
        QCOMPARE(b.automation("au_1").value("enabled").toBool(), false);
        b.applyAutomation({{"action", "run"}, {"automation", a2}, {"run", QVariantMap{{"status", "running"}}}});
        QCOMPARE(toasts.count(), 0);
        b.applyAutomation({{"action", "run"}, {"automation", a2}, {"notify", true}, {"run", QVariantMap{{"status", "error"}, {"error", "exit\n1"}}}});
        QCOMPARE(toasts.count(), 1);
        QCOMPARE(toasts.at(0).at(0).toString(), QString("Nightly <b>deps</b> failed: exit 1")); // (shown as plain text)
        b.applyAutomation({{"action", "deleted"}, {"automation", a2}});
        QCOMPARE(b.automations().size(), 0);
        QCOMPARE(changed.count(), 5);
        QCOMPARE(Backend::automationToast({{"automation", a}, {"run", QVariantMap{{"status", "needs_you"}}}}), QString("Nightly <b>deps</b> needs you"));
        QCOMPARE(Backend::automationToast({{"automation", a}, {"run", QVariantMap{{"status", "done"}}}}), QString("Nightly <b>deps</b> finished"));
        QCOMPARE(Backend::automationToast({{"automation", a}, {"run", QVariantMap{{"status", "running"}}}}), QString());
    }

    // In the transcript: a helper-mode run's start is its own row; an agent's pause or delete
    // shows with its reason; changes the user made in the popup don't.
    void automationsInTheTranscript() {
        ChatModel m;
        const QVariantMap a{{"id", "au_1"}, {"name", "Changelog"}};
        m.apply(ev(1, "automation_ran", {{"automation", "au_1"}, {"name", "Changelog"}, {"child", "t9"}, {"run", QVariantMap{{"id", 3}}}}));
        m.apply(ev(2, "automation", {{"action", "updated"}, {"automation", a}, {"by", "user"}}));
        m.apply(ev(3, "automation", {{"action", "paused"}, {"automation", a}, {"by", "t1"}, {"reason", "the user\nasked"}}));
        m.apply(ev(4, "automation", {{"action", "deleted"}, {"automation", a}, {"by", "t1"}, {"reason", "done with it"}}));
        m.apply(ev(5, "automation", {{"action", "created"}, {"automation", a}, {"by", "t1"}})); // (its approval card says so)
        m.apply(ev(6, "schedule_ran", {{"schedule", "Old one"}, {"child", "t8"}}));
        QCOMPARE(m.rowCount(), 4);
        QCOMPARE(m.items()[0].kind, QString("automation"));
        QCOMPARE(m.items()[0].status, QString("ran"));
        QCOMPARE(m.items()[0].title, QString("Changelog"));
        QCOMPARE(m.items()[0].meta.value("child").toString(), QString("t9"));
        QCOMPARE(m.items()[1].status, QString("paused"));
        QCOMPARE(m.items()[1].detail, QString("the user asked"));
        QCOMPARE(m.items()[2].status, QString("deleted"));
        QCOMPARE(m.items()[2].meta.value("automation").toMap().value("id").toString(), QString("au_1")); // (for Restore)
        QCOMPARE(m.items()[3].kind, QString("system")); // the legacy event still reads
        // an automation approval resolves in place, with its outcome
        m.apply(ev(7, "approval", {{"id", "ib_5"}, {"action", "automation_save"}, {"op", "create"}}));
        m.apply(ev(8, "approval_resolved", {{"id", "ib_5"}, {"approved", false}, {"action", "automation_save"}, {"outcome", "replaced"},
                                            {"message", "the user saved their own version"}, {"automation_id", "au_2"}}));
        QCOMPARE(m.items()[4].status, QString("declined"));
        QCOMPARE(m.items()[4].meta.value("outcome").toString(), QString("replaced"));
        QCOMPARE(m.items()[4].meta.value("automation_id").toString(), QString("au_2"));
    }

    // The editor's timetable control: a loaded cron opens on its preset, switching presets
    // keeps the time, and every change reports the definition (cron, once_at, tz).
    void schedulePickerReportsTheDefinition() {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        QLocale::setDefault(QLocale(QLocale::English, QLocale::UnitedKingdom));
        Theme theme;
        Backend backend("http://127.0.0.1:1");
        Schedule schedule;
        QQuickView view;
        view.engine()->addImageProvider("icon", new IconProvider);
        view.rootContext()->setContextProperty("theme", &theme);
        view.rootContext()->setContextProperty("backend", &backend);
        view.rootContext()->setContextProperty("schedule", &schedule);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.setSource(QUrl("qrc:/SchedulePicker.qml"));
        QCOMPARE(view.status(), QQuickView::Ready);
        view.resize(640, 420);
        QObject *p = view.rootObject();
        QSignalSpy changed(p, SIGNAL(changed(QString, double, QString)));
        QMetaObject::invokeMethod(p, "load", Q_ARG(QVariant, "30 7 * * 1-5"), Q_ARG(QVariant, 0), Q_ARG(QVariant, "Europe/Sofia"));
        QCOMPARE(p->property("preset").toString(), QString("weekdays"));
        QCOMPARE(p->property("words").toString(), QString("Weekdays at 07:30"));
        QCOMPARE(changed.count(), 0); // loading isn't an edit
        QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "weekly"));
        QCOMPARE(changed.count(), 1);
        QCOMPARE(changed.last().at(0).toString(), QString("30 7 * * 1"));
        QCOMPARE(changed.last().at(2).toString(), QString("Europe/Sofia"));
        QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "hourly"));
        QCOMPARE(changed.last().at(0).toString(), QString("30 * * * *"));
        QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "once")); // the next 07:30
        QCOMPARE(changed.last().at(0).toString(), QString()); // (once_at instead of a cron)
        const double once = changed.last().at(1).toDouble();
        QVERIFY(once > QDateTime::currentMSecsSinceEpoch());
        QVERIFY(once <= QDateTime::currentMSecsSinceEpoch() + 24 * 3600'000.0);
        QCOMPARE(Schedule::parts(qint64(once), "Europe/Sofia").value("minute").toInt(), 30);
        QMetaObject::invokeMethod(p, "choose", Q_ARG(QVariant, "cron"));
        QCOMPARE(changed.last().at(0).toString(), QString("30 7 * * *"));
        QCOMPARE(changed.last().at(1).toDouble(), 0.0);
        // a legacy definition without a zone keeps the server's time on offer
        QMetaObject::invokeMethod(p, "load", Q_ARG(QVariant, "0 3 * * *"), Q_ARG(QVariant, 0), Q_ARG(QVariant, ""));
        QCOMPARE(p->property("legacyZone").toBool(), true);
        QCOMPARE(p->property("preset").toString(), QString("daily"));
        QLocale::setDefault(QLocale::system());
    }
};

QTEST_MAIN(SwitchboardTests)
#include "switchboard_tests.moc"
