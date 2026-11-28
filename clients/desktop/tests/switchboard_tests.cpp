#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "chatmodel.h"
#include "markdown.h"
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
    void previewSandboxAllowsOnlyBundledFiles() {
        QVERIFY(PreviewSandbox::allowed(QUrl("qrc:/preview/mermaid.min.js")));
        QVERIFY(PreviewSandbox::allowed(QUrl("data:image/png;base64,AAAA")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("qrc:/Main.qml")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("qrc:/preview/../Main.qml")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("https://example.com/x.png")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("http://127.0.0.1:7777/api/v1/projects")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("file:///etc/passwd")));
        QVERIFY(!PreviewSandbox::allowed(QUrl("blob:qrc://x")));
    }

    void markdownNeverLoadsRemoteImages() {
        Theme theme(QDir::tempPath() + "/sb-no-theme");
        Markdown md(&theme);
        const QString html = md.render("![x](https://evil.example/t.png) and <img src=\"https://evil.example/u.png\">", 14);
        QVERIFY(!html.contains("<img", Qt::CaseInsensitive));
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
        auto row = [](const char *id, const char *state, bool hidden = false) {
            return QVariantMap{{"key", QString("t:") + id}, {"threadId", id}, {"state", state}, {"hidden", hidden}};
        };
        m.update({row("a", "idle"), row("b", "idle")});
        QSignalSpy reset(&m, &QAbstractItemModel::modelReset);
        QSignalSpy changed(&m, &QAbstractItemModel::dataChanged);
        QSignalSpy inserted(&m, &QAbstractItemModel::rowsInserted);
        QSignalSpy removed(&m, &QAbstractItemModel::rowsRemoved);
        m.update({row("a", "working"), row("b", "idle")}); // state change: one row signalled
        QCOMPARE(reset.count(), 0);
        QCOMPARE(changed.count(), 1);
        m.update({row("a", "working"), row("c", "idle"), row("b", "idle")}); // a helper appears
        QCOMPARE(inserted.count(), 1);
        QCOMPARE(m.rowCount(), 3);
        QCOMPARE(m.data(m.index(1), ThreadModel::IdRole).toString(), QString("c"));
        m.update({row("a", "working"), row("b", "idle")}); // ...and is archived away
        QCOMPARE(removed.count(), 1);
        m.update({row("a", "working"), row("b", "idle", true)}); // filtered by the archive search
        QCOMPARE(reset.count(), 0);
        QCOMPARE(m.data(m.index(1), ThreadModel::HiddenRole).toBool(), true);
        QCOMPARE(m.data(m.index(0), ThreadModel::DepthRole).toInt(), 0); // typed default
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

    void themeFallsBack() {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }
};

QTEST_MAIN(SwitchboardTests)
#include "switchboard_tests.moc"
