#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <QtTest>

#include "chatmodel.h"
#include "hostsetup.h"
#include "backend.h"
#include "markdown.h"
#include "netguard.h"
#include "previewsandbox.h"
#include "theme.h"
#include "threadmodel.h"
#include <QSignalSpy>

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

    void toolProgressUpdatesInPlace() {
        ChatModel m;
        m.apply(ev(0, "tool_progress", {{"id", "c1"}, {"title", "bash"}, {"status", "in_progress"}}));
        m.apply(ev(9, "tool_call", {{"id", "c1"}, {"title", "go test"}, {"status", "completed"}, {"output", "ok"}}));
        QCOMPARE(m.rowCount(), 1);
        QCOMPARE(m.items()[0].status, QString("completed"));
        QCOMPARE(m.items()[0].detail, QString("ok"));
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
};

QTEST_MAIN(SwitchboardTests)
#include "switchboard_tests.moc"
