#pragma once
// What the tests share: stand-ins for the server, the desktop's services and the app's window,
// and the made-up data they show.

#include <QDir>
#include <QDateTime>
#include <QFile>
#include <QIcon>
#include <QTemporaryDir>
#include <QQuickTextDocument>
#include <QTextBlock>
#include <QTextLayout>
#include <QTextDocument>
#include <QTextFrame>
#include <QTextList>
#include <QTextTable>
#include <QRandomGenerator>
#include <QSettings>
#include <QAccessible>
#include <QAction>
#include <QtTest>
#include <ctime>
#include <numeric>
#include <QtWebEngineQuick>
#ifdef Q_OS_UNIX
#include <unistd.h>
#include <csignal>
#include <sys/stat.h>
#endif

#include "chatmodel.h"
#include "clipboard.h"
#include "highlighter.h"
#include "translator.h"
#include "devicescreen.h"
#include "diffmodel.h"
#include "hostsetup.h"
#include "iconprovider.h"
#include "posterimage.h"
#include "loopbackauth.h"
#include <QNetworkInterface>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QTcpSocket>
#include <QElapsedTimer>
#include <QPointer>
#include "backend.h"
#include "blobplayer.h"
#include "netguard.h"
#include "uploads.h"
#include "videoreview.h"
#include "markdown.h"
#include "keyedmodel.h"
#include "hexcolors.h"
#include "mentions.h"
#include "netguard.h"
#include "notifier.h"
#include "soundchime.h"
#include <QAudioDevice>
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>
#include <QMediaDevices>
#include <QDBusMetaType>
#include <QDBusMessage>
#include <QtEndian>
#include "prefs.h"
#include "meshroute.h"
#include "serveraddress.h"
#include "previewsandbox.h"
#include "schedule.h"
#include "semver.h"
#include "swbctl.h"
#include <QCryptographicHash>
#include <QDesktopServices>
#include "scrolling.h"
#include <QTimeZone>
#include "motion.h"
#include "theme.h"
#include "appfont.h"
#include "threadmodel.h"
#include "tip.h"
#include <QSignalSpy>
#include <QPainter>
#include <QPdfDocument>
#include <QBuffer>
#include <QImage>
#include <QMimeData>
#include <QWheelEvent>
#include <QStyleHints>
#include <QJSValue>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQmlExpression>
#include <tuple>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrlQuery>
#include <QQmlEngine>
#include <QQuickItem>
#include <QQuickView>
#include <QQmlComponent>
#include <QTcpServer>
#include <QThreadPool>

// Stand-ins for the desktop's notification service and the chime (notifier.h): what was shown
// (every show, in order, and what's on screen now) and closed, and how often it chimed.
struct FakeSink : NotificationSink {
    bool up = true;
    QList<QPair<int, Note>> shown;
    QList<int> closedKeys;
    QHash<int, Note> open;
    bool available() const override { return up; }
    void show(int key, const Note &n) override {
        shown.append({key, n});
        open.insert(key, n);
    }
    void close(int key) override {
        closedKeys << key;
        open.remove(key);
    }
    void setUp(bool on) {
        up = on;
        emit availableChanged();
    }
};
struct FakeChime : Chime {
    int plays = 0;
    void play() override { ++plays; }
};

// A notification service as the specification describes it, for a bus of the test's own (never
// the desktop's): what DBusNotifications sends arrives here as a real service would get it, and
// its signals go back over the bus.
class FakeNotificationService : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.Notifications")
public:
    struct Sent {
        uint id = 0, replaces = 0;
        QString summary, body;
        QStringList actions;
        QVariantMap hints;
        int timeout = 0;
    };
    QList<Sent> sent;
    QList<uint> closed;
    QStringList caps{"body", "body-markup", "actions", "persistence"};
    uint next = 40;
    bool dismissOnReplace = false; // the one to replace was dismissed just before: closed, then shown as new
public slots:
    uint Notify(const QString &, uint replaces, const QString &, const QString &summary, const QString &body,
                const QStringList &actions, const QVariantMap &hints, int timeout) {
        uint id = replaces;
        if (!replaces) {
            id = ++next;
        } else if (dismissOnReplace) {
            emit NotificationClosed(replaces, 2);
            id = ++next;
        }
        sent.append(Sent{id, replaces, summary, body, actions, hints, timeout});
        return id;
    }
    void CloseNotification(uint id) {
        closed << id;
        emit NotificationClosed(id, 3);
    }
    QStringList GetCapabilities() { return caps; }
signals:
    void ActionInvoked(uint id, const QString &action);
    void ActivationToken(uint id, const QString &token);
    void NotificationClosed(uint id, uint reason);
};

// The settings portal, as far as MotionPreference asks it.
using PortalSettings = QMap<QString, QVariantMap>;
Q_DECLARE_METATYPE(PortalSettings)
class FakeSettingsPortal : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.freedesktop.portal.Settings")
public:
    PortalSettings all;
    int reads = 0;
public slots:
    PortalSettings ReadAll(const QStringList &) { ++reads; return all; }
signals:
    void SettingChanged(const QString &group, const QString &key, const QDBusVariant &value);
};

// A message bus for one test: dbus-daemon with an address of its own. The address alone is not
// enough: in a container without a session for the uid (no passwd entry, no XDG_RUNTIME_DIR)
// the daemon can print an address and die, or accept a connection it cannot serve — so start()
// proves the bus by connecting to it, and the test skips where a real desktop's bus is missing.
struct PrivateBus {
    QProcess daemon;
    QString address;
    bool start() {
        const QString exe = QStandardPaths::findExecutable("dbus-daemon");
        if (exe.isEmpty())
            return false;
        daemon.start(exe, {"--session", "--nofork", "--print-address"});
        if (!daemon.waitForStarted(5000) || !daemon.waitForReadyRead(5000))
            return false;
        address = QString::fromUtf8(daemon.readLine()).trimmed();
        if (address.isEmpty() || daemon.state() != QProcess::Running)
            return false;
        QDBusConnection probe = QDBusConnection::connectToBus(address, "sb-test-probe");
        const bool ok = probe.isConnected();
        QDBusConnection::disconnectFromBus("sb-test-probe");
        return ok;
    }
    ~PrivateBus() {
        QDBusConnection::disconnectFromBus("sb-test-app");
        QDBusConnection::disconnectFromBus("sb-test-service");
        daemon.kill();
        daemon.waitForFinished(3000);
    }
};

// Qt's test locations for one test (~/.qttest): what the app keeps in its cache isn't written
// to the real one.
struct TestPaths {
    TestPaths() { QStandardPaths::setTestModeEnabled(true); }
    ~TestPaths() { QStandardPaths::setTestModeEnabled(false); }
};

// A QML harness for one component of the app (as qrc:/ files: its siblings resolve), with the
// texts it shows and the warnings QML printed. With SB_SHOTS set, shot() saves a picture there.
// While switchboard_record films the tests (SB_RECORDING set): each step's result stays on
// screen a moment before the next and typing goes at a readable pace, so a reviewer can follow.
// Qt 6 doesn't wait for events sent to a window (QTest::mouseClick on a QQuickView), whatever
// QTEST_EVENT_DELAY says: the harnesses pause themselves (switchboard-core: runner/record.ts).
inline bool recording() {
    static const bool on = qEnvironmentVariableIsSet("SB_RECORDING");
    return on;
}
inline void stepPause() {
    if (recording())
        QTest::qWait(700);
}
inline int keyPause() { return recording() ? 80 : 2; }

// The context of a component's own file, where its ids are (one built on another, as the modals
// on ModalFrame, has children of both files).
inline QQmlContext *ownContext(QObject *component) {
    const QString file = "/" + QString(component->metaObject()->className()).section("_QMLTYPE_", 0, 0) + ".qml";
    QQmlContext *first = nullptr; // (not every child has one: a Rectangle's border)
    for (QObject *c : component->findChildren<QObject *>())
        if (QQmlContext *context = qmlContext(c)) {
            if (context->baseUrl().path().endsWith(file))
                return context;
            if (!first)
                first = context;
        }
    return first ? first : qmlContext(component);
}

// Same place on two drawn frames in a row (two polls with no frame between prove nothing).
inline bool settledOn(QQuickWindow &view, QQuickItem *item, int timeoutMs = 10000) {
    QElapsedTimer t;
    t.start();
    QPointF last(qQNaN(), qQNaN());
    while (t.elapsed() < timeoutMs) {
        QSignalSpy frame(&view, &QQuickWindow::frameSwapped);
        view.update();
        if (!frame.wait(1000))
            continue;
        const QPointF p = item->mapToScene({});
        if (p == last)
            return true;
        last = p;
    }
    return false;
}

// the mouse, on the middle of an item
inline void clickOn(QQuickWindow *view, QQuickItem *item) {
    QTest::mouseClick(view, Qt::LeftButton, {}, item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint());
}

// Everything in it where it was for 150 ms of drawn frames: its page is made and nothing moves.
inline bool still(QQuickWindow *w, QQuickItem *root, int timeoutMs = 10000) {
    std::function<void(QQuickItem *, QList<QRectF> &)> look = [&](QQuickItem *item, QList<QRectF> &out) {
        for (QQuickItem *c : item->childItems())
            if (c->isVisible()) {
                out << QRectF(c->x(), c->y(), c->width(), c->height());
                look(c, out);
            }
    };
    QList<QRectF> last;
    QElapsedTimer all, since;
    all.start();
    since.start();
    while (all.elapsed() < timeoutMs) {
        QSignalSpy frame(w, &QQuickWindow::frameSwapped);
        w->update();
        if (!frame.wait(1000))
            continue;
        QList<QRectF> now;
        look(root, now);
        if (now != last)
            since.restart();
        else if (since.elapsed() >= 150)
            return true;
        last = now;
    }
    return false;
}

struct QmlHarness {
    Theme theme;
    Backend backend;
    FakeSink sink;
    FakeChime chime;
    Notifier notifier{&backend, &sink, &chime};
    Schedule schedule;
    QQuickView view;
    QStringList warnings;
    explicit QmlHarness(int w = 720, int h = 640, const QString &server = "http://127.0.0.1:1") : backend(server) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        QObject::connect(view.engine(), &QQmlEngine::warnings, [this](const QList<QQmlError> &ws) {
            for (const auto &x : ws)
                warnings << x.toString();
        });
        view.engine()->addImageProvider("icon", new IconProvider);
        view.rootContext()->setContextProperty("theme", &theme);
        view.rootContext()->setContextProperty("backend", &backend);
        view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
        view.rootContext()->setContextProperty("schedule", &schedule);
        view.rootContext()->setContextProperty("notifier", &notifier);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(w, h);
    }
    bool load(const QByteArray &qml) {
        QQmlComponent c(view.engine());
        c.setData(qml, QUrl("qrc:/harness.qml"));
        QObject *o = c.create(view.rootContext());
        if (!o) {
            warnings << c.errorString();
            return false;
        }
        view.setContent(QUrl("qrc:/harness.qml"), nullptr, o);
        view.show();
        return QTest::qWaitForWindowExposed(&view);
    }
    QObject *find(const QString &name) const { return view.rootObject()->findChild<QObject *>(name); }
    QString texts(QQuickItem *from = nullptr) const {
        QStringList out;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems())
                if (c->isVisible()) {
                    if (c->inherits("QQuickText") || c->inherits("QQuickTextEdit"))
                        out << c->property("text").toString();
                    walk(c);
                }
        };
        walk(from ? from : view.contentItem());
        return out.join("\n");
    }
    // js in a component's own scope: its properties and the ids inside it
    QVariant eval(QObject *component, const QString &js) {
        QQmlExpression e(ownContext(component), component, js);
        const QVariant v = e.evaluate();
        if (e.hasError())
            warnings << e.error().toString();
        return v;
    }
    void type(const QString &text) { // (one key at a time, each settled as between real keystrokes)
        for (const QChar c : text) {
            QTest::keyClick(&view, c.toLatin1());
            QTest::qWait(keyPause());
        }
        stepPause();
    }
    void click(QQuickItem *item) {
        if (!settledOn(view, item, 2000))
            qWarning("click: %s still moving after 2 s", qPrintable(item->objectName()));
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseMove(&view, at);
        QTest::mouseClick(&view, Qt::LeftButton, {}, at);
        stepPause();
    }
    bool settled(QQuickItem *item, int timeoutMs = 10000) { return settledOn(view, item, timeoutMs); }
    void shot(const QString &name) {
        const QString dir = qEnvironmentVariable("SB_SHOTS");
        if (dir.isEmpty())
            return;
        QTest::qWait(400); // (animations settle)
        view.grabWindow().save(dir + "/" + name + ".png");
    }
};

inline QVariantMap ev(qint64 id, const QString &type, const QVariantMap &payload) {
    return {{"id", id}, {"type", type}, {"payload", payload}, {"ts", 1}};
}

// Esc reaches a Popup only along the focus chain: Qt delivers the key to the item holding the
// active focus, and the popup gets it when it opens. On a busy machine that handover is not
// guaranteed to have happened when "opened" turns true, and the press is then dropped (the
// artifact viewer's Esc-close assertion, seen failing on a loaded container). Wait for the state
// the press needs, then press once — never press until it works.
inline void pressEscapeOnPopup(QQuickWindow *w, QObject *popup) {
    QTRY_VERIFY(popup->property("activeFocus").toBool()); // ("focus" alone only says it asks for it)
    QTest::keyClick(w, Qt::Key_Escape);
}

// The time this thread actually ran, in microseconds. A wall clock also counts the time the
// scheduler gives other work, and the longer of two loads is delayed more: under contention the
// ratio of two wall-clock loads drifted past narrationLoadScales' scaling bound while the load
// itself stayed linear (measured: 5 of 20 runs under CPU load, ratios up to 9.9 for a 4x size).
// CPU time counts only our own execution, so the ratio reflects the work, not the machine's busyness.
inline qint64 cpuMicros() {
#ifdef CLOCK_THREAD_CPUTIME_ID
    timespec ts {};
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts) == 0)
        return (qint64(ts.tv_sec) * 1000000000 + ts.tv_nsec) / 1000;
#endif
    static QElapsedTimer wall; // (no thread CPU clock here: the wall clock, started once)
    static bool started = false;
    if (!started) {
        wall.start();
        started = true;
    }
    return wall.nsecsElapsed() / 1000;
}

// An agent's turn as a small model writes it (measured on a real chat): a line before almost
// every tool call, and a closing line after its report. Stored order, in the agent's own chat
// (th_h, started by th_lead); times a second apart from base (ms).
inline QVariantList narratedTurn(qint64 base = 1700000000000) {
    QVariantList out;
    qint64 id = 0;
    auto add = [&](const QString &type, const QVariantMap &p) {
        ++id;
        out << QVariantMap{{"id", id}, {"thread_id", "th_h"}, {"type", type}, {"payload", p}, {"ts", base + id * 1000}};
    };
    auto tool = [&](const char *callId, const char *kind, const QString &title) {
        add("tool_call", {{"id", callId}, {"kind", kind}, {"title", title}, {"status", "completed"}});
    };
    auto say = [&](const char *msgId, const QString &text) { add("assistant_text", {{"message_id", msgId}, {"text", text}}); };
    add("agent_message", {{"from", "th_lead"}, {"to", "th_h"}, {"kind", "task"},
                          {"text", "Add an `abs_` function to calc.py with a test. Don't change `neg`."}});
    add("run_started", {});
    add("reasoning", {{"message_id", "r1"}});
    tool("c1", "read", "calc.py");
    tool("c2", "read", "test_calc.py");
    say("m1", "Repo is clear: `calc.py` with simple functions, `test_calc.py` with pytest tests. I'll extend both.");
    tool("c3", "edit", "calc.py");
    say("m2", "Now the test. I'll extend the existing `test_calc.py` following its conventions.");
    tool("c4", "edit", "test_calc.py");
    tool("c5", "execute", "pip install pytest");
    say("m3", "pytest installed. Running the tests now.");
    tool("c6", "execute", "pytest -q");
    say("m4", "All 6 tests pass including `test_abs`. Let me verify my diff touches only abs_ (nothing related to neg), then commit.");
    tool("c7", "execute", "git diff --stat");
    tool("c8", "execute", "git commit -am \"Add abs_\"");
    say("m5", "Tree is clean, tests pass. Reporting now.");
    add("agent_message", {{"from", "th_h"}, {"to", "th_lead"}, {"kind", "report"},
                          {"text", "Added `abs_(x)` to `calc.py`, with `test_abs` in `test_calc.py`.\n\n- **6 tests pass** (`pytest -q`)\n- `neg` unchanged\n- committed on `sb/th_h`"}});
    tool("c9", "other", "switchboard_report");
    say("m6", "Task complete — reported to the orchestrator.");
    add("status", {{"status", "idle"}});
    add("run_finished", {});
    return out;
}

// A work row as the narration tests compare it: what it shows and what it opens to, not
// when (live rows are timed by this computer's clock).
inline QStringList narrationShape(const ChatModel &m) {
    QStringList out;
    for (const auto &it : m.items()) {
        QStringList log;
        for (const QVariant &v : it.meta.value("log").toList()) {
            const QVariantMap e = v.toMap();
            log << (e.contains("note") ? "note:" + e.value("note").toString()
                                       : e.value("stage").toString() + "/" + e.value("subject").toString());
        }
        out << QStringList{it.kind, it.status, it.text, it.meta.value("steps").toString(), it.meta.value("notes").toString(),
                           it.meta.value("caption").toString(), log.join(" > ")}.join(" | ");
        if (it.meta.contains("said_after")) // (the line under a question or report card)
            out.last() += " | said:" + it.meta.value("said_after").toString();
    }
    return out;
}

// The stored turn as it streams live: text in deltas first, a call's progress (its bare
// name) before its result, thinking before its record, and the report's call before the
// report (stored after it). A status that ends the turn ends streaming first, as the app does.
inline void applyLive(ChatModel &m, const QVariantList &stored) {
    QSet<QString> started;
    for (int i = 0; i < stored.size(); ++i) {
        const QVariantMap e = stored.at(i).toMap();
        const QString type = e.value("type").toString();
        const QVariantMap p = e.value("payload").toMap();
        auto progress = [&](const QVariantMap &call) {
            const QString kind = call.value("kind").toString(), title = call.value("title").toString();
            const QString bare = title.startsWith("switchboard_") ? title : kind == "execute" ? "bash" : kind;
            QVariantMap pe{{"type", "tool_progress"}, {"thread_id", e.value("thread_id")},
                           {"payload", QVariantMap{{"id", call.value("id")}, {"kind", kind}, {"title", bare}, {"status", "in_progress"}}}};
            m.apply(pe);
            started.insert(call.value("id").toString());
        };
        if (type == "assistant_text") {
            const QString t = p.value("text").toString();
            for (const QString &part : {t.left(t.size() / 2), t.mid(t.size() / 2)})
                m.apply({{"type", "assistant_delta"}, {"thread_id", e.value("thread_id")}, {"payload", QVariantMap{{"message_id", p.value("message_id")}, {"text", part}}}});
            m.flushPending();
        } else if (type == "reasoning") {
            m.apply({{"type", "reasoning_delta"}, {"payload", QVariantMap{{"message_id", p.value("message_id")}, {"text", "…"}}}});
        } else if (type == "agent_message" && p.value("kind") == "report") {
            for (int j = i + 1; j < stored.size(); ++j) {
                const QVariantMap c = stored.at(j).toMap().value("payload").toMap();
                if (stored.at(j).toMap().value("type") == "tool_call" && c.value("title") == "switchboard_report") {
                    progress(c);
                    break;
                }
            }
        } else if (type == "tool_call" && !started.contains(p.value("id").toString())) {
            progress(p);
        } else if (type == "status" && p.value("status") != "running") {
            m.endStreaming();
        }
        m.apply(e);
    }
}

// A hand-written live sequence (an agent's chat, th_h): events as they stream, the ones never
// stored included (tool_progress, assistant_delta, reasoning_delta). The stored ones are
// numbered in order (ids and times), as the server stores them.
inline QVariantList liveSeq(const QList<QPair<QString, QVariantMap>> &events) {
    QVariantList out;
    qint64 id = 0;
    for (const auto &[type, p] : events) {
        QVariantMap e{{"type", type}, {"thread_id", "th_h"}, {"payload", p}};
        if (type != "tool_progress" && type != "assistant_delta" && type != "reasoning_delta") {
            ++id;
            e.insert("id", id);
            e.insert("ts", 1700000000000 + id * 1000);
        }
        out << e;
    }
    return out;
}

// What history has of a live sequence: its stored events, in order.
inline QVariantList storedOf(const QVariantList &live) {
    QVariantList out;
    for (const QVariant &v : live)
        if (v.toMap().value("id").toLongLong() > 0)
            out << v;
    return out;
}

// Applies a live sequence as the app does (a status that isn't running ends streaming first).
inline void runLive(ChatModel &m, const QVariantList &live, int upTo = -1) {
    for (int i = 0; i < live.size() && (upTo < 0 || i < upTo); ++i) {
        const QVariantMap e = live.at(i).toMap();
        const QString status = e.value("payload").toMap().value("status").toString();
        if (e.value("type") == "status" && status != "running" && status != "starting")
            m.endStreaming();
        m.apply(e);
        m.flushPending();
    }
}

// What the agent said and where it went, in order, without where the steps are: each message
// or card (kind: text, and its line under it) and each line of narration (note: text).
inline QStringList saidShape(const ChatModel &m) {
    QStringList out;
    for (const auto &it : m.items()) {
        if (it.kind == "work") {
            for (const QVariant &v : it.meta.value("log").toList())
                if (v.toMap().contains("note"))
                    out << "note: " + v.toMap().value("note").toString();
            continue;
        }
        out << it.kind + ": " + it.text + (it.meta.contains("said_after") ? " | under: " + it.meta.value("said_after").toString() : QString());
    }
    return out;
}

// token text → kind name, for checking what the highlighter makes of a sample
inline QHash<QString, QString> kindsOf(const QString &code, const QString &lang) {
    QHash<QString, QString> out;
    for (const Highlight::Token &t : Highlight::tokenize(code, lang))
        out.insert(code.mid(t.start, t.length), Highlight::kindName(t.kind));
    return out;
}

// the items named name under item, through the visual tree (delegates and popups included)
// (a delegate's `property var` may hold its model row still wrapped as a JS value)
inline QVariant asVariant(const QVariant &v) { return v.metaType() == QMetaType::fromType<QJSValue>() ? v.value<QJSValue>().toVariant() : v; }

inline bool overviewTabsFit(QQuickWindow *w) {
    auto *tabs = w->findChild<QQuickItem *>("overviewTabs");
    if (!tabs || !tabs->isVisible()) return true;
    qreal right = 0;
    for (QQuickItem *t : tabs->childItems())
        if (t->objectName() == "overviewTab") right = qMax(right, t->x() + t->width());
    return right > 0 && right <= tabs->parentItem()->width() + 0.5;
}

inline QList<QQuickItem *> itemsNamed(QQuickItem *item, const QString &name) {
    QList<QQuickItem *> out;
    if (!item)
        return out;
    if (item->objectName() == name)
        out << item;
    for (QQuickItem *c : item->childItems())
        out << itemsNamed(c, name);
    return out;
}

// unfold every FixHelp in every window (a cause shows only its Fix button until pressed)
inline int openFixes() {
    int n = 0;
    for (QWindow *w : QGuiApplication::allWindows())
        if (auto *qw = qobject_cast<QQuickWindow *>(w))
            for (QQuickItem *b : itemsNamed(qw->contentItem(), "fixOpen"))
                if (b->parentItem() && !b->parentItem()->property("opened").toBool()) { b->parentItem()->setProperty("opened", true); ++n; }
    return n;
}

// the texts a view shows (items that are visible, inside visible ones), one a line
inline QStringList shownTexts(const QQuickView &view) {
    QStringList out;
    std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
        for (QQuickItem *c : i->childItems())
            if (c->isVisible() && c->opacity() > 0.01) {
                if (c->inherits("QQuickText") || c->inherits("QQuickTextEdit"))
                    out << c->property("text").toString();
                walk(c);
            }
    };
    walk(view.contentItem());
    return out;
}

// A stand-in for the server's Git connections API (GET/PATCH/POST under /api/v1/connections),
// in this process: it keeps what was asked, can answer late (so a second submit lands while
// the first is on its way) and can refuse the next change.
struct MockGitHost {
    struct Req {
        QString method, path;
        QJsonObject body;
        QString query; // (after the ?)
        QMap<QString, QString> headers; // (as sent, names as they arrived)
    };
    QTcpServer server;
    QJsonArray conns;
    QList<Req> log;
    int delayMs = 0;    // PATCH and POST answer this late
    int getDelayMs = 0; // GETs answer this late
    int cutAfter = -1;  // >= 0: answers are cut off after this many bytes of their body
    int failStatus = 0; // PATCH and POST are refused with this status and failError
    QString failError;
    // answers a request first when it returns true (other APIs than Git connections)
    std::function<bool(const Req &, int &status, QByteArray &body)> custom;
    // requests it says true to are answered only at release() (made when they came, sent then)
    std::function<bool(const Req &)> held;
    QList<std::pair<Req, std::function<void()>>> waiting;
    void release(const QString &method, const QString &path) {
        for (qsizetype i = waiting.size() - 1; i >= 0; --i)
            if (waiting[i].first.method == method && waiting[i].first.path == path)
                waiting.takeAt(i).second();
    }
    int holding(const QString &method, const QString &path) const {
        return int(std::count_if(waiting.cbegin(), waiting.cend(), [&](const auto &w) { return w.first.method == method && w.first.path == path; }));
    }
    QByteArray headers; // more header lines for the answer being made ("X-Total-Count: 3\r\n"): custom sets them, one answer takes them

    MockGitHost() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection())
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock] { read(sock); });
        });
    }
    QString url() const { return "http://127.0.0.1:" + QString::number(server.serverPort()); }
    int count(const QString &method, const QString &path) const {
        int n = 0;
        for (const Req &r : log)
            n += r.method == method && r.path == path;
        return n;
    }
    QList<Req> changes() const { // everything but the reads
        QList<Req> out;
        for (const Req &r : log)
            if (r.method != "GET")
                out << r;
        return out;
    }
    static QJsonObject github(const QString &id, const QString &name, const QString &account, const QString &auth) {
        return {{"id", id}, {"kind", "github"}, {"name", name}, {"account", account}, {"auth", auth}, {"ready", true}, {"expiry", ""}};
    }

private:
    void read(QTcpSocket *sock) {
        const QByteArray all = sock->peek(1 << 20);
        const int head = all.indexOf("\r\n\r\n");
        if (head < 0)
            return;
        int length = 0;
        for (const QByteArray &line : all.left(head).split('\n'))
            if (line.toLower().startsWith("content-length:"))
                length = line.mid(15).trimmed().toInt();
        if (all.size() < head + 4 + length)
            return;
        sock->readAll();
        const QList<QByteArray> first = all.left(all.indexOf('\r')).split(' ');
        QMap<QString, QString> hdrs;
        const QList<QByteArray> headLines = all.left(head).split('\n');
        for (int i = 1; i < headLines.size(); ++i) {
            const int c = headLines[i].indexOf(':');
            if (c > 0)
                hdrs.insert(QString::fromLatin1(headLines[i].left(c)), QString::fromUtf8(headLines[i].mid(c + 1).trimmed()));
        }
        Req req{QString::fromLatin1(first.value(0)), QString::fromUtf8(first.value(1)).section('?', 0, 0).mid(7), // (without /api/v1)
                QJsonDocument::fromJson(all.mid(head + 4, length)).object(), QString::fromUtf8(first.value(1)).section('?', 1), hdrs};
        log << req;
        int status = 200;
        headers.clear();
        const QByteArray body = answer(req, status);
        const QByteArray more = headers;
        auto send = [sock, status, body, more, cut = cutAfter] {
            sock->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\nConnection: close\r\n" + more + "Content-Length: " +
                        QByteArray::number(body.size()) + "\r\n\r\n" + (cut >= 0 ? body.left(cut) : body));
            sock->disconnectFromHost();
        };
        if (held && held(req))
            waiting << std::pair{req, std::function<void()>([sock = QPointer(sock), send] { if (sock) send(); })};
        else if (const int late = req.method == "GET" ? getDelayMs : delayMs; late > 0)
            QTimer::singleShot(late, sock, send);
        else
            send();
    }
    QByteArray answer(const Req &req, int &status) {
        if (QByteArray out; custom && custom(req, status, out))
            return out;
        auto json = [](const QJsonValue &v) { return v.isArray() ? QJsonDocument(v.toArray()).toJson() : QJsonDocument(v.toObject()).toJson(); };
        if (req.method == "GET") {
            if (req.path == "/connections")
                return json(conns);
            if (req.path.endsWith("/repos"))
                return R"([{"full_name":"a/one"},{"full_name":"a/two"}])";
            return "{}";
        }
        if (failStatus) {
            status = failStatus;
            return json(QJsonObject{{"error", failError}});
        }
        if (req.method == "PATCH") {
            for (int i = 0; i < conns.size(); ++i) {
                QJsonObject c = conns[i].toObject();
                if ("/connections/" + c["id"].toString() != req.path)
                    continue;
                if (req.body.contains("name"))
                    c["name"] = req.body["name"];
                if (req.body.contains("token")) { // a good token: the account works again
                    c["ready"] = true;
                    c["expiry"] = "";
                    c.remove("error");
                }
                conns[i] = c;
                return json(c);
            }
            status = 404;
            return R"({"error":"not found"})";
        }
        if (req.method == "POST" && req.path == "/connections/github/token") {
            const QJsonObject c = github("c" + QString::number(conns.size() + 1), req.body["name"].toString(), "new-account", "pat");
            conns.append(c);
            status = 201;
            return json(c);
        }
        if (req.method == "POST" && req.path == "/connections/github")
            return R"({"url":"about:blank"})"; // (nothing the app would open)
        return "{}";
    }
};

// Settings → Git on its own, talking to a MockGitHost.
struct GitSettingsHarness {
    Theme theme;
    Backend backend;
    QQuickView view;
    QStringList warnings;
    QObject *git = nullptr;
    explicit GitSettingsHarness(const QString &server) : backend(server) {
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        QObject::connect(view.engine(), &QQmlEngine::warnings, [this](const QList<QQmlError> &ws) {
            for (const auto &x : ws)
                warnings << x.toString();
        });
        backend.setEngine(view.engine());
        view.engine()->addImageProvider("icon", new IconProvider);
        view.rootContext()->setContextProperty("theme", &theme);
        view.rootContext()->setContextProperty("backend", &backend);
        view.rootContext()->setContextProperty("swbctl", Swbctl::shared());
    }
    void type(const QString &text) { // into whatever has the focus
        for (const QChar c : text) {
            QTest::keyClick(&view, c.toLatin1());
            if (recording())
                QTest::qWait(keyPause());
        }
        stepPause();
    }
    bool load() {
        QQmlComponent c(view.engine());
        c.setData("import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Controls.Material\nRectangle { width: 820; height: 1100; color: Ui.bg;"
                  " Material.theme: Material.Dark; Material.accent: theme.accent; Material.background: Ui.raised; Material.foreground: Ui.strong;"
                  " Flickable { anchors.fill: parent; anchors.margins: 24; contentHeight: g.implicitHeight; GitConnections { id: g; objectName: \"git\"; width: parent.width } } }",
                  QUrl("qrc:/gitsettingsharness.qml"));
        QObject *root = c.create(view.rootContext());
        if (!root) {
            warnings << c.errorString();
            return false;
        }
        view.setContent(QUrl("qrc:/gitsettingsharness.qml"), nullptr, root);
        view.show();
        view.requestActivate();
        git = root->findChild<QObject *>("git");
        return git && QTest::qWaitForWindowExposed(&view);
    }
    // in the pane's own scope: `git`, and the ids of its fields (ghName, ghToken)
    QVariant eval(const QString &js) {
        QQmlExpression e(qmlContext(git->findChildren<QObject *>(Qt::FindDirectChildrenOnly).first()), git, js);
        const QVariant v = e.evaluate();
        if (e.hasError())
            warnings << e.error().toString();
        return v;
    }
    // the one item called name that is showing (rows keep their hidden editors)
    QQuickItem *showing(const QString &name) const {
        for (QQuickItem *i : itemsNamed(view.contentItem(), name))
            if (i->isVisible())
                return i;
        return nullptr;
    }
    // pause false: the first of two quick clicks (a recording's pause between them would let the
    // first one's answer arrive and take the button away)
    void click(QQuickItem *item, bool pause = true) {
        if (!settledOn(view, item, 2000))
            qWarning("click: %s still moving after 2 s", qPrintable(item->objectName())); // (a step that just opened has moved things)
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseMove(&view, at);
        QTest::mouseClick(&view, Qt::LeftButton, {}, at);
        if (pause)
            stepPause();
    }
    void shot(const QString &name) {
        const QString dir = qEnvironmentVariable("SB_SHOTS");
        if (dir.isEmpty())
            return;
        QTest::qWait(500); // (animations settle)
        view.grabWindow().save(dir + "/" + name + ".png");
    }
};

inline QString segmentSummary(const QList<Markdown::Segment> &segments) {
    QStringList out;
    for (const auto &s : segments)
        out << (s.kind == Markdown::Segment::Code ? QString("code[%1%2]:%3").arg(s.lang, s.closed ? "" : ",open", s.text)
                                                  : QString("md:%1").arg(s.text));
    return out.join(" | ");
}

// Two Anthropic accounts with a model of the same name, and OpenRouter with an embedding model
// and one without tools (the mention picker's tests).
inline QVariantList twoAccounts() {
    auto m = [](const char *pid, const char *name, const char *label, QVariant tools = true) {
        QVariantMap caps{{"label", label}};
        if (tools.isValid()) caps.insert("tools", tools);
        return QVariantMap{{"id", QString(pid) + "/" + name}, {"provider_id", pid}, {"name", name}, {"caps", caps}};
    };
    return {m("pv_w", "claude-opus-5-5", "Claude Opus 5.5"), m("pv_w", "claude-haiku-5", "Claude Haiku 5"),
            m("pv_p", "claude-opus-5-5", "Claude Opus 5.5"), m("pv_p", "claude-sonnet-5", "Claude Sonnet 5"),
            m("pv_o", "openai/gpt-6", "OpenAI: GPT-6"), m("pv_o", "qwen/qwen3-embedding", "Qwen: Qwen3 Embedding", QVariant()),
            m("pv_o", "acme/chatty", "Acme: Chatty", false)};
}
inline QVariantList twoAccountProviders() {
    return {QVariantMap{{"id", "pv_w"}, {"name", "Work"}, {"kind", "anthropic"}},
            QVariantMap{{"id", "pv_p"}, {"name", "Personal"}, {"kind", "anthropic"}},
            QVariantMap{{"id", "pv_o"}, {"name", "OpenRouter"}, {"kind", "openrouter"}}};
}

// An HTML artifact as the html-artifact skill teaches: opted in to the theme, everything
// inline, a canvas that redraws on sb-theme; it records what the sandbox let it do.
inline QByteArray themedDemoPage() {
    return R"html(<!doctype html>
<html lang="en"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width, initial-scale=1">
<meta name="switchboard-theme" content="app"><title>Sprint board</title>
<style>
body{margin:0;padding:20px;background:var(--sb-bg,#fff);color:var(--sb-text,#222);font:var(--sb-font-size,14px)/1.5 var(--sb-font,sans-serif)}
h1{margin:0 0 4px;font-size:20px;color:var(--sb-strong,#000)}
.sub{color:var(--sb-muted,#666);margin:0 0 16px}
.grid{display:grid;grid-template-columns:repeat(3,1fr);gap:10px;margin-bottom:14px}
.card{background:var(--sb-surface,#f4f4f4);border:1px solid var(--sb-line,#ddd);border-radius:var(--sb-radius,8px);padding:12px}
.n{font-size:24px;font-weight:600;color:var(--sb-strong,#000)}.l{color:var(--sb-muted,#666);font-size:12px}
.ok{color:var(--sb-ok,green)}.warn{color:var(--sb-warn,orange)}.bad{color:var(--sb-bad,red)}
button{background:var(--sb-accent,#36c);color:var(--sb-on-accent,#fff);border:0;border-radius:var(--sb-radius,6px);padding:8px 14px;font:inherit;margin-right:6px}
button.ghost{background:var(--sb-accent-soft,#eef);color:var(--sb-accent,#36c)}
canvas{width:100%;height:160px;display:block;background:var(--sb-surface-2,#eee);border-radius:var(--sb-radius,8px);margin-top:14px}
code{font-family:var(--sb-mono,monospace);background:var(--sb-surface,#eee);padding:1px 5px;border-radius:4px}
</style></head><body>
<h1>Sprint board</h1><p class="sub">Follows the app's theme through <code>--sb-*</code> variables.</p>
<div class="grid"><div class="card"><div class="n ok">18</div><div class="l">Done</div></div>
<div class="card"><div class="n warn">5</div><div class="l">In review</div></div>
<div class="card"><div class="n bad">2</div><div class="l">Blocked</div></div></div>
<button>Start sprint</button><button class="ghost">Export</button>
<canvas id="c"></canvas>
<script>
var cv=document.getElementById('c'),g=cv.getContext('2d'),pal={};
window.__themeEvents=0;
function readTheme(){var s=getComputedStyle(document.documentElement);function v(n,d){return s.getPropertyValue(n).trim()||d}
pal={a:v('--sb-accent','#36c'),i:v('--sb-info','#0aa'),o:v('--sb-ok','#3a3'),m:v('--sb-magenta','#a3a'),t:v('--sb-muted','#888')}}
function draw(){var w=cv.width=cv.clientWidth*devicePixelRatio,h=cv.height=cv.clientHeight*devicePixelRatio;g.clearRect(0,0,w,h);
var d=[3,5,4,7,6,9,8,11,10,13],cs=[pal.a,pal.i,pal.o,pal.m],bw=w/d.length;
for(var k=0;k<d.length;k++){g.fillStyle=cs[k%4];var bh=d[k]/13*(h-24);g.fillRect(k*bw+bw*0.2,h-bh-12,bw*0.6,bh)}
g.strokeStyle=pal.t;g.lineWidth=2;g.beginPath();g.moveTo(0,h-11);g.lineTo(w,h-11);g.stroke()}
readTheme();draw();
addEventListener('sb-theme',function(){window.__themeEvents++;readTheme();draw()});
try{eval('1');window.__evalResult='ok'}catch(e){window.__evalResult='blocked'}
try{window.__webgl=document.createElement('canvas').getContext('webgl')?'on':'none'}catch(e){window.__webgl='none'}
try{localStorage.setItem('x','1');window.__storage='ok'}catch(e){window.__storage='blocked'}
window.__ready=true;
</script></body></html>)html";
}

// Omarchy-style palettes for pictures in both looks.
inline QByteArray paletteToml(const QString &look) {
    if (look == "light")
        return "accent = \"#1e66f5\"\nbackground = \"#eff1f5\"\nlighter_background = \"#dce0e8\"\ndark_background = \"#e3e4e8\"\nselection = \"#ccd0da\"\n"
               "muted = \"#acb0be\"\nforeground = \"#4c4f69\"\nbright_foreground = \"#4c4f69\"\ndark_foreground = \"#9ca0b0\"\nred = \"#d20f39\"\n"
               "green = \"#40a02b\"\nyellow = \"#df8e1d\"\ncyan = \"#179299\"\nmagenta = \"#ea76cb\"\n";
    return "accent = \"#7aa2f7\"\nbackground = \"#1a1b26\"\nlighter_background = \"#24283b\"\ndark_background = \"#16161e\"\nselection = \"#283457\"\n"
           "muted = \"#414868\"\nforeground = \"#a9b1d6\"\nbright_foreground = \"#c0caf5\"\ndark_foreground = \"#565f89\"\nred = \"#f7768e\"\n"
           "green = \"#9ece6a\"\nyellow = \"#e0af68\"\ncyan = \"#7dcfff\"\nmagenta = \"#bb9af7\"\n";
}

// The context panel tests' chat (the same set the Android sheet demos): the categories plus the
// last answer sum to the context (88,160 + 1,240 = 89,400), cached + new to the input.
inline const QString gaugeFixture =
    "{ limit: 200000, context: 89400, known: true, output: 1240, tps: 58, ttft_ms: 1200, compactions: 1,"
    "  compact_at: 185000, compact_kind: \"summary\","
    "  breakdown: { system: 1866, instructions: 6792, agent_tools: 9485, mcp_tools: 3412, conversation: 54200, tool_results: 12405, cached: 66000, new: 22160 } }";

// The context gauge at its own size in a window, in a look's palette: `place` puts it.
struct GaugeHarness {
    QTemporaryDir dir;
    std::unique_ptr<Theme> theme;
    QmlHarness h;
    explicit GaugeHarness(const QString &look, int w = 760, int height = 620) : h(w, height) {
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        if (colors.open(QIODevice::WriteOnly))
            colors.write(paletteToml(look));
        colors.close();
        theme = std::make_unique<Theme>(dir.path());
        h.view.rootContext()->setContextProperty("theme", theme.get());
    }
    bool load(const QString &stats, const QString &place = "x: 40; y: 40") {
        return h.load(("import QtQuick\nItem {\n    Rectangle { anchors.fill: parent; color: Ui.bg }\n"
                       "    ContextGauge { objectName: \"gauge\"; " + place + "; stats: (" + stats + ") }\n}").toUtf8());
    }
    QQuickItem *gauge() const { return qobject_cast<QQuickItem *>(h.find("gauge")); }
    QObject *tip() const { return h.find("ctxTip"); }
    QQuickItem *panel() const { return qvariant_cast<QQuickItem *>(tip()->property("contentItem")); }
    // the mouse onto the gauge's bar: true once the panel is open. (It enters the window at a
    // spot away from the gauge first: a window's first move only brings the mouse in.)
    bool open() {
        QQuickItem *g = gauge();
        if (!g)
            return false;
        QTest::mouseMove(&h.view, QPoint(2, h.view.height() - 2));
        QTest::qWait(50);
        QTest::mouseMove(&h.view, g->mapToScene(QPointF(12, g->height() / 2)).toPoint());
        return QTest::qWaitFor([&] { return tip()->property("opened").toBool(); }, 4000);
    }
};

// The app's views against a server (a MockGitHost, or nothing at 127.0.0.1:1), in a look
// ("dark" or "light"), with everything QML reaches: the chat pane, Settings panes, dialogs.
// Pictures for the image tests: a PNG per sha, w x h, a colour and a big number on it,
// served by host as the server's blobs.
inline QByteArray pngOf(int w, int h, QColor color, const QString &label) {
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(color);
    QPainter p(&img);
    p.setPen(QPen(Qt::white, 6));
    p.drawRect(img.rect().adjusted(3, 3, -4, -4));
    QFont f = p.font();
    f.setPixelSize(qMin(w, h) / 3);
    p.setFont(f);
    p.drawText(img.rect(), Qt::AlignCenter, label);
    p.end();
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}
// A long screenshot: a page of numbered lines, the last one marked.
inline QByteArray longPageOf(int w, int h) {
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(QColor("#f7f8fa"));
    QPainter p(&img);
    QFont f = p.font();
    f.setPixelSize(16);
    p.setFont(f);
    const int row = 40, n = h / row;
    for (int i = 0; i < n; i++) {
        p.fillRect(16, i * row + 4, w - 32, row - 8, i == n - 1 ? QColor("#ffd9a8") : i % 2 ? QColor("#ffffff") : QColor("#e8eef8"));
        p.setPen(QColor("#1d2430"));
        p.drawText(QRect(32, i * row, w - 64, row), Qt::AlignVCenter,
                   i == n - 1 ? QString("Line %1: the end of the page").arg(i + 1) : QString("Line %1: checkout step finished in %2 ms").arg(i + 1).arg(120 + i * 7 % 90));
    }
    p.end();
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "PNG");
    return out;
}
// A video poster as the server makes one: a JPEG frame (a gradient and a title on it).
inline QByteArray posterJpeg(const QString &title, QColor from, QColor to) {
    QImage img(1280, 720, QImage::Format_RGB32);
    QPainter p(&img);
    QLinearGradient g(0, 0, 1280, 720);
    g.setColorAt(0, from);
    g.setColorAt(1, to);
    p.fillRect(img.rect(), g);
    p.setPen(Qt::white);
    QFont f = p.font();
    f.setPixelSize(96);
    p.setFont(f);
    p.drawText(img.rect(), Qt::AlignCenter, title);
    p.end();
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "JPEG", 90);
    return out;
}
// Damaged copies of a JPEG that Qt's reader still "reads": cut off half way, and a run of the
// scan overwritten with junk after a stray marker (junk alone can pass for a scan: no warning).
inline QByteArray truncatedJpeg(const QByteArray &jpeg) { return jpeg.left(jpeg.size() / 2); }
inline QByteArray scrambledJpeg(QByteArray jpeg) {
    const int from = jpeg.size() / 2;
    for (int k = from; k < from + 400 && k < jpeg.size() - 2; ++k)
        if (uchar(jpeg[k]) != 0xff && uchar(jpeg[k - 1]) != 0xff)
            jpeg[k] = char((k * 37) & 0x7f);
    jpeg[from] = char(0xff);
    jpeg[from + 1] = char(0xd3);
    return jpeg;
}
inline void serveBlobs(MockGitHost &host, const QHash<QString, QByteArray> &blobs) {
    // (posters and pictures load through the disk cache: a copy left by an earlier test would skip the fetch)
    const QDir cache(QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/attachments");
    for (const QString &f : cache.entryList({"*-poster", "*-picture"}, QDir::Files))
        QFile::remove(cache.filePath(f));
    host.custom = [blobs](const MockGitHost::Req &r, int &status, QByteArray &out) {
        if (!r.path.startsWith("/blobs/"))
            return false;
        const QString sha = r.path.mid(7);
        if (!blobs.contains(sha))
            status = 404;
        out = blobs.value(sha);
        return true;
    };
}

// A small PDF for QtPdf: pages of the given sizes (points), each with a blue block and a line of
// text ("Page N" unless texts says otherwise), in Helvetica (built into every PDF reader).
inline QByteArray tinyPdf(const QList<QSizeF> &pages, const QStringList &texts = {}) {
    QList<QByteArray> objs; // object i + 1
    const int n = pages.size();
    QByteArray kids;
    for (int i = 0; i < n; ++i)
        kids += QByteArray::number(4 + 2 * i) + " 0 R ";
    objs << "<< /Type /Catalog /Pages 2 0 R >>";
    objs << "<< /Type /Pages /Kids [" + kids + "] /Count " + QByteArray::number(n) + " >>";
    objs << "<< /Type /Font /Subtype /Type1 /BaseFont /Helvetica >>";
    for (int i = 0; i < n; ++i) {
        const int w = int(pages[i].width()), h = int(pages[i].height());
        const QByteArray text = texts.value(i, QString("Page %1").arg(i + 1)).toLatin1();
        const QByteArray stream = "0.18 0.42 0.87 rg 72 " + QByteArray::number(h / 2) + " " + QByteArray::number(w - 144) + " 90 re f\n"
                                + "0 0 0 rg BT /F1 28 Tf 72 " + QByteArray::number(h - 110) + " Td (" + text + ") Tj ET";
        objs << "<< /Type /Page /Parent 2 0 R /MediaBox [0 0 " + QByteArray::number(w) + " " + QByteArray::number(h)
                    + "] /Resources << /Font << /F1 3 0 R >> >> /Contents " + QByteArray::number(5 + 2 * i) + " 0 R >>";
        objs << "<< /Length " + QByteArray::number(stream.size()) + " >>\nstream\n" + stream + "\nendstream";
    }
    QByteArray out = "%PDF-1.4\n";
    QList<qsizetype> offsets;
    for (int i = 0; i < objs.size(); ++i) {
        offsets << out.size();
        out += QByteArray::number(i + 1) + " 0 obj\n" + objs[i] + "\nendobj\n";
    }
    const qsizetype xref = out.size();
    out += "xref\n0 " + QByteArray::number(objs.size() + 1) + "\n0000000000 65535 f \n";
    for (qsizetype o : offsets)
        out += QByteArray::number(o).rightJustified(10, '0') + " 00000 n \n";
    out += "trailer\n<< /Size " + QByteArray::number(objs.size() + 1) + " /Root 1 0 R >>\nstartxref\n" + QByteArray::number(xref) + "\n%%EOF\n";
    return out;
}

// The attachment cache in a temporary directory for one test (a preview fetched by an earlier
// run, or by the user's own app, would hide a fetch).
// A fake server for the video work: chunked uploads (raw bodies, any size), blobs with Range,
// the small attachment route and messages. Each request is read whole before it is answered.
// Misbehaviours on purpose: a PATCH torn half-way (the connection drops after half its bytes
// were taken), one answered 409 with the server's offset, one answered 404 (swept); a blob cut
// off after some bytes.
struct VideoHost {
    struct Req {
        QString method, path, query; // path without /api/v1
        QByteArray body;
        QHash<QByteArray, QByteArray> headers; // lower-case names
    };
    QTcpServer server;
    QHash<QTcpSocket *, QByteArray> pending;
    QList<Req> log;
    bool limits = true;            // GET /uploads/limits answers (else 404, an older server)
    qint64 chunk = 256 * 1024;     // what create says
    QByteArray part;               // the upload's bytes so far
    qint64 size = 0;
    QString id;
    int ids = 0;
    int patches = 0;
    int tearAt = -1;               // the n-th PATCH (1-based) is torn
    int mismatchAt = -1;           // the n-th PATCH answers 409 with the offset
    int sweptAt = -1;              // the n-th PATCH answers 404
    int failCreate = 0;            // create answers this status (0: works)
    int failPatchAt = -1;          // the n-th PATCH answers failPatch (507: no room, 503: stalled)
    int failPatch = 0;
    int busyAt = -1;               // the n-th PATCH answers 409 "another request is writing", the offset where it began
    int completeBusy = 0;          // this many completes answer 409 without an offset (one still running)
    bool completeGone = false;     // complete answers 404 (the upload's chat was deleted)
    QHash<QString, QJsonObject> artifacts; // GET /artifacts/{id}: these, else 404
    QHash<QString, QByteArray> blobs;
    int blobCut = -1;              // the next blob answer stops after this many bytes (once)
    qint64 blobHold = -1;          // the next one waits after this many, until letGo() (once)
    bool blobRanges = true;        // a Range is honoured (else the whole file comes)
    QPointer<QTcpSocket> held;
    QByteArray heldRest;
    QByteArray attachment;         // the small route's last body
    QString attachmentName;
    QJsonObject message;           // the last message posted

    VideoHost() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock] { read(sock); });
                QObject::connect(sock, &QTcpSocket::disconnected, sock, [this, sock] { pending.remove(sock); sock->deleteLater(); });
            }
        });
    }
    // the server's sockets go with it, after pending: one that closes then must not reach pending
    ~VideoHost() {
        for (QTcpSocket *sock : server.findChildren<QTcpSocket *>())
            QObject::disconnect(sock, nullptr, nullptr, nullptr);
    }
    QString url() const { return "http://127.0.0.1:" + QString::number(server.serverPort()); }
    int count(const QString &method, const QString &prefix) const {
        int n = 0;
        for (const Req &r : log)
            n += r.method == method && r.path.startsWith(prefix);
        return n;
    }
    static QString sha(const QByteArray &b) { return QString::fromLatin1(QCryptographicHash::hash(b, QCryptographicHash::Sha256).toHex()); }
    void reply(QTcpSocket *sock, int status, const QByteArray &body, const QByteArray &more = {}, qint64 cut = -1) {
        sock->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\nConnection: close\r\n" + more
                    + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + (cut >= 0 ? body.left(cut) : body));
        sock->flush();
        sock->disconnectFromHost();
    }
    void letGo() {
        if (held) {
            held->write(heldRest);
            held->flush();
            held->disconnectFromHost();
        }
        held = nullptr;
    }
    static QByteArray json(const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }
    void read(QTcpSocket *sock) {
        QByteArray &all = pending[sock];
        all += sock->readAll();
        const int head = all.indexOf("\r\n\r\n");
        if (head < 0)
            return;
        Req req;
        qint64 length = 0;
        const QList<QByteArray> lines = all.left(head).split('\n');
        for (int i = 1; i < lines.size(); ++i) {
            const QByteArray l = lines[i].trimmed();
            const int c = l.indexOf(':');
            if (c > 0)
                req.headers.insert(l.left(c).trimmed().toLower(), l.mid(c + 1).trimmed());
        }
        length = req.headers.value("content-length").toLongLong();
        if (all.size() < head + 4 + length)
            return;
        const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
        const QString target = QString::fromUtf8(first.value(1));
        req.method = QString::fromLatin1(first.value(0));
        req.path = target.section('?', 0, 0).mid(7);
        req.query = target.section('?', 1);
        req.body = all.mid(head + 4, length);
        all.clear();
        log << req;
        answer(sock, req);
    }
    void answer(QTcpSocket *sock, const Req &req) {
        const QString p = req.path;
        if (req.method == "GET" && p == "/uploads/limits") {
            if (!limits)
                return reply(sock, 404, json({{"error", "not found"}}));
            return reply(sock, 200, json({{"max_file", 4294967296.0}, {"max_message", 8589934592.0}, {"max_files", 10}, {"chunk", double(chunk)}}));
        }
        if (req.method == "POST" && p.endsWith("/uploads") && p.startsWith("/threads/")) {
            if (failCreate)
                return reply(sock, failCreate, json({{"error", "no"}}));
            const QJsonObject b = QJsonDocument::fromJson(req.body).object();
            size = qint64(b["size"].toDouble());
            part.clear();
            id = QString("up_%1").arg(++ids, 32, 10, QChar('0'));
            return reply(sock, 201, json({{"id", id}, {"name", b["name"]}, {"size", double(size)}, {"offset", 0}, {"chunk", double(chunk)}}));
        }
        if (p.startsWith("/uploads/up_")) {
            const QString uid = p.section('/', 2, 2);
            if (uid != id)
                return reply(sock, req.method == "DELETE" ? 204 : 404, req.method == "DELETE" ? QByteArray() : json({{"error", "unknown upload"}}));
            if (req.method == "PATCH") {
                ++patches;
                const qint64 at = req.query.section('=', 1).toLongLong();
                if (patches == failPatchAt)
                    return reply(sock, failPatch, json({{"error", failPatch == 507 ? "not enough disk space on the server" : "the upload stalled: no bytes for 120 seconds"}}));
                if (patches == sweptAt) {
                    id.clear();
                    return reply(sock, 404, json({{"error", "unknown upload"}}));
                }
                if (patches == busyAt)
                    return reply(sock, 409, json({{"error", "another request is writing this upload"}, {"offset", double(at)}}));
                if (at != part.size() || patches == mismatchAt)
                    return reply(sock, 409, json({{"error", "offset mismatch"}, {"offset", double(part.size())}}));
                if (patches == tearAt) { // half of it lands, then the connection drops
                    part += req.body.left(req.body.size() / 2);
                    sock->abort();
                    return;
                }
                part += req.body;
                return reply(sock, 200, json({{"offset", double(part.size())}}));
            }
            if (req.method == "GET")
                return reply(sock, 200, json({{"id", id}, {"size", double(size)}, {"offset", double(part.size())}}));
            if (req.method == "POST" && p.endsWith("/complete")) {
                if (completeGone)
                    return reply(sock, 404, json({{"error", "unknown upload"}}));
                if (completeBusy > 0) {
                    --completeBusy;
                    return reply(sock, 409, json({{"error", "another request is writing this upload"}}));
                }
                if (part.size() != size)
                    return reply(sock, 409, json({{"error", "upload incomplete"}, {"offset", double(part.size())}}));
                const QString s = sha(part);
                blobs.insert(s, part);
                return reply(sock, 201, json({{"sha", s}, {"name", "big.mp4"}, {"mime", "video/mp4"}, {"size", double(size)}}));
            }
            if (req.method == "DELETE") {
                id.clear();
                part.clear();
                return reply(sock, 204, {});
            }
        }
        if (req.method == "POST" && p.endsWith("/attachments") && p.startsWith("/threads/")) {
            attachment = req.body;
            attachmentName = QUrl::fromPercentEncoding(req.query.section('=', 1).toUtf8());
            const QString s = sha(req.body);
            blobs.insert(s, req.body);
            return reply(sock, 200, json({{"sha", s}, {"name", attachmentName}, {"mime", "application/json"}, {"size", double(req.body.size())}}));
        }
        if (req.method == "POST" && p.endsWith("/messages")) {
            message = QJsonDocument::fromJson(req.body).object();
            return reply(sock, 200, json({{"id", 1}}));
        }
        if (req.method == "GET" && p.startsWith("/artifacts/")) {
            const auto it = artifacts.constFind(p.mid(11));
            return it == artifacts.constEnd() ? reply(sock, 404, json({{"error", "no such artifact"}})) : reply(sock, 200, json(*it));
        }
        if (req.method == "GET" && p.startsWith("/blobs/")) {
            const QByteArray b = blobs.value(p.mid(7));
            if (b.isNull())
                return reply(sock, 404, json({{"error", "no such file"}}));
            const QByteArray range = req.headers.value("range");
            const qint64 cut = std::exchange(blobCut, -1), hold = std::exchange(blobHold, -1);
            const bool part = blobRanges && range.startsWith("bytes=");
            const qint64 from = part ? range.mid(6).split('-').value(0).toLongLong() : 0;
            const QByteArray last = part ? range.mid(6).split('-').value(1) : QByteArray();
            const qint64 to = last.isEmpty() ? b.size() : last.toLongLong() + 1;
            if (from >= b.size())
                return reply(sock, 416, json({{"error", "range"}}));
            const QByteArray body = b.mid(from, to - from);
            const QByteArray more = !part ? QByteArray()
                : "Content-Range: bytes " + QByteArray::number(from) + "-" + QByteArray::number(to - 1) + "/" + QByteArray::number(b.size()) + "\r\n";
            if (hold < 0)
                return reply(sock, part ? 206 : 200, body, more, cut);
            sock->write("HTTP/1.1 " + QByteArray(part ? "206" : "200") + " X\r\nConnection: close\r\n" + more + "Content-Length: " + QByteArray::number(body.size()) + "\r\n\r\n" + body.left(hold));
            sock->flush();
            held = sock;
            heldRest = body.mid(hold);
            return;
        }
        reply(sock, 200, "{}");
    }
};

struct TempCache {
    QTemporaryDir dir;
    QByteArray old = qgetenv("XDG_CACHE_HOME");
    TempCache() { qputenv("XDG_CACHE_HOME", dir.path().toUtf8()); }
    ~TempCache() {
        if (old.isEmpty())
            qunsetenv("XDG_CACHE_HOME");
        else
            qputenv("XDG_CACHE_HOME", old);
    }
};

// The chat's column, without what stands beside it.
inline qreal columnOf(QQuickWindow *w) {
    auto *chat = w->findChild<QQuickItem *>("chatPane");
    return chat->width() - chat->property("sideInset").toReal();
}

// Runs `js` in the window's own scope (Main.qml's ids): what a removed key used to do.
inline void winDo(QQuickWindow *w, const char *js) {
    QQmlExpression e(qmlContext(w), w, QString::fromLatin1(js));
    e.evaluate();
    if (e.hasError())
        qWarning() << "winDo:" << e.error().toString();
}

struct AppHarness {
    QTemporaryDir themeDir;
    std::unique_ptr<Theme> theme;
    std::unique_ptr<Markdown> md;
    PreviewSandbox preview;
    Clipboard clipboard;
    CanvasExport canvasExport;
    Schedule schedule;
    Backend backend;
    FakeSink sink;
    FakeChime chime;
    Notifier notifier{&backend, &sink, &chime};
    QQuickView view; // (last: it goes first)
    QStringList warnings;
    AppHarness(const QString &server, const QString &look = "dark", int w = 1000, int h = 720) : backend(server) {
        // (SB_SHOTS_GPU: the platform's graphics, for pictures of what the software renderer
        // leaves out, such as MultiEffect's rounded thumbnails; e.g. under xvfb-run with -platform xcb)
        if (qEnvironmentVariableIsEmpty("SB_SHOTS_GPU"))
            QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
        QDir(themeDir.path()).mkpath("theme");
        QFile colors(themeDir.path() + "/theme/colors.toml");
        if (colors.open(QIODevice::WriteOnly))
            colors.write(paletteToml(look));
        colors.close();
        theme = std::make_unique<Theme>(themeDir.path());
        md = std::make_unique<Markdown>(theme.get());
        QObject::connect(view.engine(), &QQmlEngine::warnings, [this](const QList<QQmlError> &ws) {
            for (const auto &x : ws)
                warnings << x.toString();
        });
        backend.setEngine(view.engine());
        view.engine()->addImageProvider("icon", new IconProvider);
        view.engine()->addImageProvider("swatch", new SwatchProvider);
        for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
                 {"theme", theme.get()}, {"backend", &backend}, {"swbctl", Swbctl::shared()}, {"markdown", md.get()}, {"preview", &preview}, {"clipboard", &clipboard}, {"canvasExport", &canvasExport}, {"schedule", &schedule},
                 {"notifier", &notifier}})
            view.rootContext()->setContextProperty(name, obj);
        view.setResizeMode(QQuickView::SizeRootObjectToView);
        view.resize(w, h);
    }
    bool load(const QByteArray &qml) {
        QQmlComponent c(view.engine());
        c.setData("import QtQuick\nimport QtQuick.Controls\nimport QtQuick.Controls.Material\n" + qml, QUrl("qrc:/appharness.qml"));
        QObject *o = c.create(view.rootContext());
        if (!o) {
            warnings << c.errorString();
            return false;
        }
        view.setContent(QUrl("qrc:/appharness.qml"), nullptr, o);
        view.show();
        view.requestActivate();
        return QTest::qWaitForWindowExposed(&view);
    }
    QObject *find(const QString &name) const { return view.rootObject()->findChild<QObject *>(name); }
    QQuickItem *showing(const QString &name) const {
        for (QQuickItem *i : itemsNamed(view.contentItem(), name))
            if (i->isVisible())
                return i;
        return nullptr;
    }
    QString texts() const {
        QStringList out;
        std::function<void(QQuickItem *)> walk = [&](QQuickItem *i) {
            for (QQuickItem *c : i->childItems())
                if (c->isVisible()) {
                    if (c->inherits("QQuickText") || c->inherits("QQuickTextEdit"))
                        out << c->property("text").toString();
                    walk(c);
                }
        };
        walk(view.contentItem());
        return out.join("\n");
    }
    // js in a component's own scope: its properties and the ids inside it
    QVariant eval(QObject *component, const QString &js) {
        QQmlExpression e(ownContext(component), component, js);
        const QVariant v = e.evaluate();
        if (e.hasError())
            warnings << e.error().toString();
        return v;
    }
    void type(const QString &text) { // (one key at a time, each settled as between real keystrokes)
        for (const QChar c : text) {
            QTest::keyClick(&view, c.toLatin1());
            QTest::qWait(keyPause());
        }
        stepPause();
    }
    // pause false: a step the test follows at once (a recording's pause would let a reply it
    // means to race arrive first)
    void key(Qt::Key k, Qt::KeyboardModifiers mods = {}, bool pause = true) {
        QTest::keyClick(&view, k, mods);
        QTest::qWait(2);
        if (pause)
            stepPause();
    }
    void click(QQuickItem *item) {
        if (!settledOn(view, item, 2000))
            qWarning("click: %s still moving after 2 s", qPrintable(item->objectName()));
        const QPoint at = item->mapToScene(QPointF(item->width() / 2, item->height() / 2)).toPoint();
        QTest::mouseMove(&view, at);
        QTest::mouseClick(&view, Qt::LeftButton, {}, at);
        stepPause();
    }
    void shot(const QString &name) {
        const QString dir = qEnvironmentVariable("SB_SHOTS");
        if (dir.isEmpty())
            return;
        QTest::qWait(450); // (animations settle)
        view.grabWindow().save(dir + "/" + name + ".png");
    }
    // what QML warned about, less what a server that isn't there causes
    QStringList bad() const {
        QStringList out;
        for (const QString &w : warnings)
            if (!w.contains("Connection refused") && !w.contains("setBackend"))
                out << w;
        return out;
    }
};

// The whole window (Main.qml) as the app runs it, on a mock server that answers every request
// (an empty list unless `custom` says otherwise), and preferences in a temporary directory;
// SwitchboardTests::seedWindow gives it a project, its main chat and two agents. With SB_SHOTS set, shot() saves pictures there.
struct MainWindowHarness {
    QTemporaryDir config;
    QByteArray oldXdg = qgetenv("XDG_CONFIG_HOME");
    bool ready = false;
    std::function<bool(const MockGitHost::Req &, int &, QByteArray &)> custom;
    MockGitHost host;
    QVariantMap patchedFeed; // (the feed test's last PATCH answer)
    Translator translator;
    // (SB_TEST_THEME / SB_TEST_HYPRCTL: a theme folder and a fake hyprctl, to look at the
    //  window in another palette or with its sidebar translucent; unset, the defaults)
    std::unique_ptr<Theme> theme = std::make_unique<Theme>(qEnvironmentVariable("SB_TEST_THEME"), nullptr,
                                                           qEnvironmentVariable("SB_TEST_HYPRCTL"));
    std::unique_ptr<Markdown> md = std::make_unique<Markdown>(theme.get());
    PreviewSandbox preview;
    Schedule schedule;
    Clipboard clipboard;
    CanvasExport canvasExport;
    HostSetup hostSetup;
    Backend backend{host.url()};
    FakeSink sink;
    FakeChime chime;
    std::unique_ptr<Notifier> notifier; // (made once its preferences are this window's own)
    QStringList warnings;
    int shotNo = 0;
    const QString pid = "pj_window";
    // (server: a real server's address instead of the mock, for an end-to-end check)
    explicit MainWindowHarness(const QString &server = QString()) : backend(server.isEmpty() ? host.url() : server) {
        host.custom = [this](const MockGitHost::Req &r, int &status, QByteArray &body) {
            if (custom && custom(r, status, body))
                return true;
            body = "[]";
            if (r.path == "/models") // (a view of the models reads them again as it opens: the ones a test put in)
                body = QJsonDocument(QJsonArray::fromVariantList(backend.models())).toJson();
            if (r.path == "/providers")
                body = QJsonDocument(QJsonArray::fromVariantList(backend.providers())).toJson();
            return true;
        };
        if (!config.isValid()) {
            notifier = std::make_unique<Notifier>(&backend, &sink, &chime);
            return;
        }
        qputenv("XDG_CONFIG_HOME", config.path().toUtf8());
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope, config.path()); // (this window's prefs only)
        notifier = std::make_unique<Notifier>(&backend, &sink, &chime);
        QDir().mkpath(config.path() + "/switchboard");
        QFile local(config.path() + "/switchboard/local"); // set up: no welcome screen
        if (!local.open(QIODevice::WriteOnly) || !QSettings().allKeys().isEmpty())
            return;
        local.close();
        ready = true; // (SwitchboardTests::seedWindow gives it its data)
    }
    ~MainWindowHarness() {
        QSettings::setPath(QSettings::NativeFormat, QSettings::UserScope,
                           oldXdg.isEmpty() ? QDir::homePath() + "/.config" : QString::fromUtf8(oldXdg));
        if (oldXdg.isEmpty())
            qunsetenv("XDG_CONFIG_HOME");
        else
            qputenv("XDG_CONFIG_HOME", oldXdg);
    }
    // (the app opens on the Dashboard; most tests are about the chat, so they start there
    //  unless they ask for the start page)
    QQuickWindow *open(std::unique_ptr<QQmlApplicationEngine> &engine, bool startPage = false) {
        engine = std::make_unique<QQmlApplicationEngine>();
        QObject::connect(engine.get(), &QQmlEngine::warnings, [this](const QList<QQmlError> &ws) {
            for (const auto &w : ws)
                warnings << w.toString();
        });
        engine->addImageProvider("icon", new IconProvider);
        engine->addImageProvider("swatch", new SwatchProvider);
        for (auto [name, obj] : std::initializer_list<std::pair<const char *, QObject *>>{
                 {"translator", &translator}, {"theme", theme.get()}, {"backend", &backend}, {"hostSetup", &hostSetup}, {"swbctl", Swbctl::shared()}, {"markdown", md.get()},
                 {"preview", &preview}, {"schedule", &schedule}, {"clipboard", &clipboard}, {"canvasExport", &canvasExport}, {"notifier", notifier.get()}})
            engine->rootContext()->setContextProperty(name, obj);
        backend.setEngine(engine.get());
        engine->load(QUrl("qrc:/Main.qml"));
        if (engine->rootObjects().isEmpty())
            return nullptr;
        auto *w = qobject_cast<QQuickWindow *>(engine->rootObjects().first());
        if (!startPage)
            w->setProperty("view", "chat");
        w->resize(1320, 860);
        w->show();
        w->requestActivate();
        return QTest::qWaitForWindowExposed(w) ? w : nullptr;
    }
    void type(QQuickWindow *w, const QString &text) {
        for (const QChar c : text) {
            QTest::keyClick(w, c.toLatin1());
            QTest::qWait(keyPause());
        }
        stepPause();
    }
    void shot(QQuickWindow *w, const QString &name) {
        const QString dir = qEnvironmentVariable("SB_SHOTS");
        if (dir.isEmpty())
            return;
        QTest::qWait(400); // (animations done)
        w->grabWindow().save(dir + QString("/window-%1-%2.png").arg(++shotNo).arg(name));
    }
    // the window's own files said nothing
    QString ownWarnings() const {
        QStringList out;
        for (const QString &w : warnings)
            if (QRegularExpression("(Main|ArtifactPanel|Canvas[A-Za-z]+|Sidebar|Settings|ArchivedPane|ChatPane|ChatDock|DockChip|ModalFrame|ArtifactViewer|PullsPanel|PullDetail|PullComments|DiffFiles|BranchDetail|BranchChanges|ChangedFileList|OverflowMenu|TimersList|Composer|OperatorEntry|OperatorPage|OperatorChangeCard|OperatorPane|Work[A-Za-z]+|GlanceRow|KeyPress|Dash[A-Za-z]+|NeedsYouView|Settle|SidebarLine)\\.qml").match(w).hasMatch())
                out << w;
        return out.join("\n");
    }
};

// A stand-in for the server's Operator (switchboard-core: docs/site/reference/operator.md) on a
// MockGitHost: GET /operator, its stream, the conversation, proposal and settings routes. Its
// stream answers the stored events after `since`, then ready, and the mock closes the answer:
// the app opens it again 1.5 s later from the highest id it saw, so what push() stores arrives
// as a live stream does, in steps. What the app asked is in the host's log.
struct FakeOperator {
    QJsonObject settings{{"enabled", true}, {"model_id", "pv_l/qwen"}, {"model_ok", true}, {"model_local", true}, {"daily_cap", 2000000},
                         {"used_today", 183402}, {"proposable", QJsonArray{"set_model_label", "set_project_machines", "set_shiny_thing"}}};
    QMap<QString, QJsonObject> convs;
    QMap<QString, QJsonObject> proposals;
    QMap<QString, QJsonObject> uploads; // by sha
    QJsonArray events; // stored, oldest first
    qint64 nextId = 1;
    int made = 0;
    QString approveAs = "applied"; // the state an approve answers
    int messageStatus = 200;       // (a message refused)
    int answerStatus = 200;        // (409: answered meanwhile)
    QStringList sinces;            // each stream's since=, in order

    static QJsonObject conv(const QString &id, const QString &scope, const QString &title, int waiting = 0, bool running = false, qint64 updated = 1) {
        return {{"id", id}, {"scope", scope}, {"scope_name", scope.isEmpty() ? "" : "Demo"}, {"title", title}, {"created", updated},
                {"updated", updated}, {"running", running}, {"waiting", waiting}};
    }
    void push(const QString &type, const QString &thread, const QJsonObject &payload, qint64 ts = 1797310590000) {
        events.append(QJsonObject{{"id", nextId++}, {"type", type}, {"thread_id", thread}, {"project_id", convs.value(thread).value("scope").toString()},
                                  {"ts", ts}, {"payload", payload}});
    }
    void putConv(const QJsonObject &c) {
        convs[c["id"].toString()] = c;
        push("op_conversation", c["id"].toString(), c);
    }
    void putProposal(const QJsonObject &p) {
        proposals[p["id"].toString()] = p;
        push("op_proposal", p["conversation_id"].toString(), p);
    }
    static QJsonObject proposal(const QString &id, const QString &conv, const QString &warning = "") {
        return {{"id", id}, {"conversation_id", conv}, {"kind", "set_project_machines"}, {"title", "Change Demo · machines"},
                {"target", QJsonObject{{"type", "project"}, {"id", "pj_window"}, {"name", "Demo"}}},
                {"changes", QJsonArray{QJsonObject{{"field", "machines"}, {"label", "Machines"}, {"before", "pier"}, {"after", "pier, atlas"}}}},
                {"effects", QJsonArray{"1 waiting agent can start on atlas", "Nothing running is restarted"}},
                {"warning", warning}, {"note", "pier has been offline since 04:12; atlas is at 12% CPU."}, {"state", "waiting"},
                {"error", ""}, {"created", 1}, {"expires", 2}, {"resolved", 0}};
    }
    bool handle(const MockGitHost::Req &r, int &status, QByteArray &body) {
        auto json = [](const QJsonValue &v) { return v.isArray() ? QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact) : QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact); };
        const QStringList parts = r.path.split('/');
        if (r.method == "GET" && r.path == "/operator") {
            QJsonArray list;
            for (const QJsonObject &c : convs)
                list.append(c);
            body = json(QJsonObject{{"settings", settings}, {"conversations", list}});
        } else if (r.method == "GET" && r.path == "/operator/stream") {
            const qint64 since = QUrlQuery(r.query).queryItemValue("since").toLongLong();
            sinces << QString::number(since);
            for (const QJsonValue &e : std::as_const(events))
                if (e["id"].toInteger() > since)
                    body += "id: " + QByteArray::number(e["id"].toInteger()) + "\nevent: message\ndata: " + json(e) + "\n\n";
            body += "event: ready\ndata: {}\n\n: ping\n\n";
        } else if (r.method == "PUT" && r.path == "/operator/settings") {
            for (auto it = r.body.begin(); it != r.body.end(); ++it)
                settings[it.key()] = it.value();
            push("op_settings", "", settings);
            body = json(settings);
        } else if (r.method == "POST" && r.path == "/operator/conversations") {
            QJsonObject c = conv("op_new" + QString::number(++made), r.body["scope"].toString(), "", 0, false, 1000 + made);
            putConv(c);
            body = json(c);
        } else if (r.method == "DELETE" && r.path == "/operator/conversations") {
            convs.clear();
            // (on the clock of the ones it makes: a replay keeps those made after it, as a server's does)
            push("op_conversation_deleted", "", QJsonObject{{"id", "*"}}, 1000 + made);
            body = R"({"ok":true})";
        } else if (r.method == "DELETE" && parts.size() == 4 && parts[2] == "conversations") {
            convs.remove(parts[3]);
            push("op_conversation_deleted", "", QJsonObject{{"id", parts[3]}});
            body = R"({"ok":true})";
        } else if (r.method == "GET" && parts.size() == 5 && parts[4] == "events") {
            QJsonArray mine;
            for (const QJsonValue &e : std::as_const(events))
                if (e["thread_id"].toString() == parts[3] && e["type"].toString() != "op_conversation")
                    mine.append(e);
            body = json(mine);
        } else if (r.method == "POST" && parts.size() == 5 && parts[4] == "messages") {
            if (messageStatus != 200) {
                status = messageStatus;
                body = R"({"error":"8 messages wait already"})";
                return true;
            }
            QJsonObject said{{"text", r.body["text"]}};
            if (r.body.contains("attachments")) {
                QJsonArray files; // (whole, as they were uploaded)
                for (const QJsonValue &a : r.body["attachments"].toArray())
                    files.append(uploads.value(a["sha"].toString()));
                said["attachments"] = files;
            }
            push("user_message", parts[3], said);
            body = R"({"ok":true})";
        } else if (r.method == "POST" && parts.size() == 5 && parts[4] == "attachments") {
            const QString name = QUrlQuery(r.query).queryItemValue("name", QUrl::FullyDecoded);
            QJsonObject ref{{"sha", QString::fromLatin1(QCryptographicHash::hash(name.toUtf8(), QCryptographicHash::Sha256).toHex())}, {"name", name},
                            {"mime", name.endsWith(".png") ? "image/png" : "text/plain"}, {"size", 5}};
            if (name.endsWith(".zip"))
                ref["note"] = "Operator can't open this file. It can pass it on to an agent.";
            uploads[ref["sha"].toString()] = ref;
            status = 201;
            body = json(ref);
        } else if (r.method == "DELETE" && parts.size() == 6 && parts[4] == "attachments") {
            body = R"({"ok":true})";
        } else if (r.method == "POST" && parts.size() == 5 && parts[4] == "stop") {
            body = R"({"ok":true})";
        } else if (r.method == "POST" && parts.size() == 5 && parts[2] == "proposals" && parts[4] == "answer") {
            if (answerStatus != 200) {
                status = answerStatus;
                body = R"({"error":"This change was answered already"})";
                return true;
            }
            QJsonObject p = proposals.value(parts[3]);
            if (p["confirm"].toBool() && r.body["answer"].toString() == "approve" && r.headers.value("X-Switchboard-Confirm") != "sbd_op") {
                status = 409;
                body = R"({"error":"confirm_required"})";
                return true;
            }
            p["state"] = r.body["answer"].toString() == "approve" ? approveAs : "denied";
            putProposal(p);
            body = json(p);
        } else if (r.method == "DELETE" && parts.size() == 6 && parts[4] == "following") {
            QJsonObject c = convs.value(parts[3]);
            QJsonArray left;
            for (const QJsonValue &f : c["following"].toArray())
                if (f["chat"].toString() != parts[5])
                    left.append(f);
            c["following"] = left;
            c["updated"] = c["updated"].toInteger() + 1;
            putConv(c);
            body = json(c);
        } else if (r.method == "POST" && r.path == "/auth/confirm") {
            status = 201;
            body = R"({"confirmation_id":"cf_op","token":"sbd_op","expires_at":1893456000000})";
        } else if (r.method == "GET" && r.path == "/operator/proposals") {
            QJsonArray list;
            for (const QJsonObject &p : proposals)
                list.append(p);
            body = json(list);
        } else {
            return false;
        }
        return true;
    }
    int count(const MockGitHost &host, const QString &method, const QString &prefix) const {
        int n = 0;
        for (const auto &r : host.log)
            n += r.method == method && r.path.startsWith(prefix);
        return n;
    }
};

// A release server for Swbctl's download tests (and the app's update requests): every request
// with its headers, answered by `handle`; an answer can be cut off partway (cutAt) after
// promising its whole length.
struct ReleaseHost {
    struct Req {
        QString method, path;
        QHash<QByteArray, QByteArray> headers; // (names in lower case)
        QByteArray body;
    };
    struct Resp {
        int status = 200;
        QByteArray body;
        QList<QPair<QByteArray, QByteArray>> headers;
        qint64 cutAt = -1;
        bool hold = false; // (the connection stays open after what was sent: a stall)
        int delayMs = 0;   // (the answer, made when the request came, is sent this much later)
    };
    QTcpServer server;
    QList<Req> log;
    std::function<Resp(const Req &)> handle;
    ReleaseHost() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf] {
                    *buf += sock->readAll();
                    const qsizetype head = buf->indexOf("\r\n\r\n");
                    if (head < 0)
                        return;
                    Req r;
                    const QList<QByteArray> lines = buf->left(head).split('\n');
                    const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
                    r.method = QString::fromLatin1(first.value(0));
                    r.path = QString::fromUtf8(first.value(1));
                    for (const QByteArray &l : lines.mid(1))
                        if (const qsizetype c = l.indexOf(':'); c > 0)
                            r.headers.insert(l.left(c).trimmed().toLower(), l.mid(c + 1).trimmed());
                    const qint64 length = r.headers.value("content-length").toLongLong();
                    if (buf->size() < head + 4 + length)
                        return;
                    r.body = buf->mid(head + 4, length);
                    buf->clear();
                    log << r;
                    const Resp a = handle ? handle(r) : Resp{404, "{}", {}, -1};
                    QByteArray out = "HTTP/1.1 " + QByteArray::number(a.status) + " X\r\nConnection: close\r\nContent-Length: " + QByteArray::number(a.body.size()) + "\r\n";
                    for (const auto &[k, v] : a.headers)
                        out += k + ": " + v + "\r\n";
                    auto send = [sock, a, out] {
                        sock->write(out + "\r\n" + (a.cutAt >= 0 ? a.body.left(a.cutAt) : a.body));
                        sock->flush();
                        if (!a.hold)
                            sock->disconnectFromHost();
                    };
                    if (a.delayMs > 0)
                        QTimer::singleShot(a.delayMs, sock, send);
                    else
                        send();
                });
            }
        });
    }
    QString url() const { return "http://127.0.0.1:" + QString::number(server.serverPort()); }
    QString other() const { return "http://localhost:" + QString::number(server.serverPort()); } // (the same server under another host name)
    QList<Req> to(const QString &path) const {
        QList<Req> out;
        for (const Req &r : log)
            if (r.path == path)
                out << r;
        return out;
    }
};

inline void writeFile(const QString &path, const QByteArray &body, bool exec = false) {
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
    f.write(body);
    f.close();
    if (exec)
        QVERIFY(f.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
}
inline QByteArray readFile(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
}

// A stand-in swbctl in dir: `version --json` says dir/version (0.2.0, schema 1, unless it
// exists); `release fetch` prints dir/fetch; `setup …` replays dir/golden (a vendored golden of
// the setup protocol) line by line, and after a need for sudo or a signature waits for the
// app's answer on stdin. Every command line goes to dir/argv, every stdin line to dir/stdin.
// With dir/hang, either then waits (until it is stopped).
inline QString fakeSwbctl(const QString &dir) {
    const QString path = dir + "/swbctl";
    writeFile(path, QString(R"SH(#!/bin/sh
d='%1'
printf '%s\n' "$*" >> "$d/argv"
if [ "$1" = version ]; then
  cat "$d/version" 2>/dev/null || echo '{"version":"0.2.0","api":2,"api_min":1,"protocol":3,"setup_schema":1}'
  exit 0
fi
if [ "$1 $2" = "release fetch" ]; then cat "$d/fetch"; [ -f "$d/hang" ] && exec sleep 30; exit 0; fi
case "$*" in *"setup machine"*) IFS= read -r s; printf '%s\n' "$s" >> "$d/stdin" ;; esac
code=0
while IFS= read -r line <&3; do
  printf '%s\n' "$line"
  case "$line" in
    *'"type":"need","what":"sudo"'*|*'"type":"need","what":"sign"'*)
      if IFS= read -r a; then printf '%s\n' "$a" >> "$d/stdin"; else echo EOF >> "$d/stdin"; fi ;;
    *'"type":"error"'*) code=1 ;;
  esac
done 3< "$d/golden"
[ -f "$d/hang" ] && exec sleep 30
exit $code
)SH").arg(dir).toUtf8(), true);
    return path;
}

// Swbctl::ensure, waited for: its error ("" when it's ready)
// a release's manifest.json naming bin as swbctl for asset, and a signature-shaped
// manifest.json.sig line (the app checks its shape; swbctl checks the signature)
inline QByteArray testManifest(const QString &version, const QString &asset, const QByteArray &bin) {
    const QJsonObject a{{"sha256", QString::fromLatin1(QCryptographicHash::hash(bin, QCryptographicHash::Sha256).toHex())}, {"size", double(bin.size())}};
    return QJsonDocument(QJsonObject{{"version", version}, {"api", 2}, {"api_min", 1}, {"assets", QJsonObject{{asset, a}}}}).toJson();
}
inline QByteArray testSigLine() { return QByteArray(64, 's').toBase64() + "\n"; }

inline QString ensureNow(Swbctl &sw, int ms = 20000) {
    QString got = "(no answer)";
    bool done = false;
    sw.ensure([&](const QString &err) { got = err; done = true; });
    QElapsedTimer t;
    t.start();
    while (!done && t.elapsed() < ms)
        QTest::qWait(20);
    return got;
}

// A chat resource as the server sends it (sizes in bytes, times in ms).
inline QJsonObject resource(const QString &thread, const QString &state, qint64 now, const QString &project = "pj", const QString &machine = "m1") {
    QJsonObject r{{"id", thread + "/docker"}, {"kind", "docker"}, {"thread_id", thread}, {"project_id", project}, {"machine_id", machine},
                  {"machine", "gmktec"}, {"state", state}, {"disk", QJsonObject{{"own", 1503238553.0}, {"shared", 0}}}, {"now", now}};
    if (state == "running" || state == "starting" || state == "stopping") {
        r["started_at"] = now - (12 * 60 + 41) * 1000;
        r["memory"] = QJsonObject{{"used", 2254857830.0}, {"limit", 12884901888.0}};
        r["cpus"] = 6;
        r["detail"] = QJsonObject{{"tier", "vm"}, {"containers", 3}, {"ports", QJsonArray{}}};
        r["stops"] = QJsonObject{{"rule", "idle"}, {"after_s", 600}, {"text", "after 10 min without Docker use, or with its chat"}};
    }
    if (state == "stopped") {
        r["by"] = "idle";
        r["reason"] = "no Docker use for 10 min";
        r["stopped_at"] = now - 14 * 60 * 1000;
    }
    if (state == "failed") {
        r["by"] = "error";
        r["reason"] = "the VM image couldn't be built: no space left on device";
    }
    // a start's steps, kept from preparing to running: a first use builds the VM image first; a
    // start here (the default) is a later one, its `start` step alone
    if (state == "preparing")
        r["progress"] = QJsonObject{{"step", "image"}, {"text", "Building the VM image on gmktec"}, {"done", 2}, {"total", 0}, {"unit", "steps"},
                                    {"steps", QJsonArray{"image", "start"}}, {"took", QJsonObject{}}};
    if (state == "starting")
        r["progress"] = QJsonObject{{"step", "start"}, {"text", "Starting the VM on gmktec"}, {"done", 0}, {"total", 1}, {"unit", "steps"},
                                    {"steps", QJsonArray{"start"}}, {"took", QJsonObject{}}};
    return r;
}
// A first use's start after its image was built (took 2:14), and its end (the start took 0:08).
inline QJsonObject firstUse(const QString &thread, const QString &state, qint64 now) {
    QJsonObject r = resource(thread, state, now);
    if (state == "starting")
        r["progress"] = QJsonObject{{"step", "start"}, {"text", "Starting the VM on gmktec"}, {"done", 1}, {"total", 2}, {"unit", "steps"},
                                    {"steps", QJsonArray{"image", "start"}}, {"took", QJsonObject{{"image", 134000}}}};
    if (state == "running")
        r["progress"] = QJsonObject{{"step", "start"}, {"text", "Started"}, {"done", 2}, {"total", 2}, {"unit", "steps"},
                                    {"steps", QJsonArray{"image", "start"}}, {"took", QJsonObject{{"image", 134000}, {"start", 8000}}}};
    return r;
}
inline QVariantMap resourceEv(const QJsonObject &r) {
    return {{"type", "resource"}, {"thread_id", r["thread_id"].toString()}, {"project_id", r["project_id"].toString()}, {"payload", r.toVariantMap()}};
}

// A chat's Android device as the server sends it (switchboard-core: client-contract.md, "Android
// devices"): Android 15, a Phone, on gmktec; running for 4:07 with `viewers` watching its screen.
inline QJsonObject device(const QString &thread, const QString &state, qint64 now, int viewers = 0) {
    QJsonObject r{{"id", thread + "/android"}, {"kind", "android"}, {"thread_id", thread}, {"project_id", "pj"}, {"machine_id", "m1"},
                  {"machine", "gmktec"}, {"state", state}, {"now", now},
                  {"disk", QJsonObject{{"own", 1610612736.0}, {"shared", 4939212390.0}, {"shared_id", "android-35"}}},
                  {"detail", QJsonObject{{"api", 35}, {"name", "Android 15"}, {"profile", "phone"}, {"width", 720}, {"height", 1600}, {"density", 320},
                                         {"serial", "emulator-5554"}, {"viewers", viewers}}}};
    if (state == "running" || state == "starting") {
        r["started_at"] = now - (4 * 60 + 7) * 1000;
        r["memory"] = QJsonObject{{"used", 2791728742.0}, {"limit", 8589934592.0}};
        r["cpus"] = 4;
        r["stops"] = QJsonObject{{"rule", "idle"}, {"after_s", 1200}, {"at", now + (6 * 60 + 30) * 1000}, {"text", "after 20 min without adb use, or with its chat"}};
    }
    if (state == "stopped") {
        r["by"] = "idle";
        r["stopped_at"] = now - 14 * 60 * 1000;
    }
    if (state == "failed") {
        r["by"] = "error";
        r["reason"] = "the emulator ran out of the device's 8 GB of memory";
    }
    if (state == "preparing")
        r["progress"] = QJsonObject{{"step", "image"}, {"text", "Downloading Android 15 (API 35)"}, {"done", 1181116006.0}, {"total", 1738815903.0}, {"unit", "bytes"},
                                    {"steps", QJsonArray{"emulator", "image", "base"}}, {"took", QJsonObject{{"emulator", 21000}}}};
    return r;
}

// A chat's browser as the server sends it (switchboard-core: client-contract.md, "Agents'
// browser"): Chrome 159, the desktop shape, on gmktec; running for 2:05 with `viewers` watching
// its page; `held` its user's own Stop.
inline QJsonObject browserRes(const QString &thread, const QString &state, qint64 now, int viewers = 0, bool held = false) {
    QJsonObject r{{"id", thread + "/browser"}, {"kind", "browser"}, {"thread_id", thread}, {"project_id", "pj"}, {"machine_id", "m1"},
                  {"machine", "gmktec"}, {"state", state}, {"now", now},
                  {"disk", QJsonObject{{"own", 39845888.0}, {"shared", 1073741824.0}, {"shared_id", "browser-root"}}},
                  {"detail", QJsonObject{{"chrome", "159.0.8154.59"}, {"shape", "desktop"}, {"width", 1280}, {"height", 800}, {"viewers", viewers},
                                         {"held", held}, {"webgl", false}}}};
    if (state == "running" || state == "starting") {
        r["started_at"] = now - (2 * 60 + 5) * 1000;
        r["memory"] = QJsonObject{{"used", 432013312.0}, {"limit", 2147483648.0}};
        r["stops"] = QJsonObject{{"rule", "idle"}, {"after_s", 300}, {"text", "after 5 min without use, or with its chat"}};
    }
    if (state == "stopped") {
        r["by"] = held ? "user" : "idle";
        r["reason"] = held ? "you stopped it" : "not used for 5 minutes";
        r["stopped_at"] = now - 3 * 60 * 1000;
    }
    if (state == "failed") {
        r["by"] = "error";
        r["reason"] = "Chrome used all of its 2 GB of memory";
    }
    if (state == "preparing")
        r["progress"] = QJsonObject{{"step", "chrome"}, {"text", "Downloading Chrome 159"}, {"done", 52428800.0}, {"total", 167772160.0}, {"unit", "bytes"},
                                    {"steps", QJsonArray{"root", "chrome", "start"}}, {"took", QJsonObject{{"root", 74000}}}};
    return r;
}

// A JPEG of one colour, as the live screen's frames are.
inline QByteArray jpegOf(const QColor &c, int w = 72, int h = 160) {
    QImage img(w, h, QImage::Format_RGB32);
    img.fill(c);
    QByteArray out;
    QBuffer buf(&out);
    buf.open(QIODevice::WriteOnly);
    img.save(&buf, "JPEG", 90);
    return out;
}

// One record of the live screen: its type, a 4-byte big-endian length, the payload.
inline QByteArray screenRecord(char type, const QByteArray &payload) {
    QByteArray out(1, type);
    char len[4];
    qToBigEndian<quint32>(quint32(payload.size()), len);
    out.append(len, 4);
    return out + payload;
}
inline QByteArray screenFrame(const QColor &c, int w = 72, int h = 160) {
    char t[8];
    qToBigEndian<quint64>(quint64(QDateTime::currentMSecsSinceEpoch()), t);
    return screenRecord('F', QByteArray(t, 8) + jpegOf(c, w, h));
}
// a frame captured at `at` (the server's ms)
inline QByteArray screenFrameAt(const QColor &c, int w, int h, qint64 at) {
    char t[8];
    qToBigEndian<quint64>(quint64(at), t);
    return screenRecord('F', QByteArray(t, 8) + jpegOf(c, w, h));
}
// a browser's M (client-contract.md, "The browser's live view"): the frames' size, the page's
// address, title and tabs (the page's own words: a title may hold markup)
inline QByteArray browserMeta(const QString &url, const QString &title, int tabs, int viewers, int w = 160, int h = 100, int n = 1) {
    return screenRecord('M', QJsonDocument(QJsonObject{{"width", w}, {"height", h}, {"css_width", 1280}, {"css_height", 800}, {"url", url}, {"title", title},
                                                       {"tabs", tabs}, {"chrome", "159.0.8154.59"}, {"max_fps", 10}, {"viewers", viewers}, {"n", n}})
                                 .toJson(QJsonDocument::Compact));
}
// an action of the agent's (A)
inline QByteArray browserAction(const QJsonObject &a) { return screenRecord('A', QJsonDocument(a).toJson(QJsonDocument::Compact)); }
inline QByteArray screenMeta(int w, int h, int viewers, int rotation = 0) {
    return screenRecord('M', QJsonDocument(QJsonObject{{"width", w}, {"height", h}, {"rotation", rotation}, {"device_width", 720},
                                                       {"device_height", 1600}, {"max_fps", 5}, {"viewers", viewers}}).toJson(QJsonDocument::Compact));
}

// A server of the live screen for the viewer's tests. GET …/resources/android/screen answers as
// `status` says: 200 a stream (its records written by the test, in whatever pieces it likes), or
// that status with the server's JSON error. Everything else: 404. It keeps each request's head
// and the streams open now (one closed by the app is gone from `open()`).
struct ScreenServer {
    QTcpServer server;
    QList<QPointer<QTcpSocket>> streams;
    QList<QByteArray> heads;
    int status = 200;
    // a refusal's words, as core's API says them (switchboard-core: internal/core/screen.go, resources.go)
    static QString serverWords(int status) {
        switch (status) {
        case 404: return "this chat has no such resource";
        case 409: return "the device isn't running";
        case 429: return "4 are watching already";
        case 503: return "the device's machine isn't answering";
        }
        return "refused: " + QString::number(status);
    }
    std::function<void(QTcpSocket *)> onOpen; // a stream just answered: its first records
    // take control's POSTs (…/browser/control, …/browser/input), as the server took them, oldest first
    struct Post {
        QString route;
        QJsonObject body;
        QByteArray head;
    };
    QList<Post> posts;
    // each POST's answer: its status and body (unset: control's take {control: "tok-1", idle_s: 300},
    // release {control: "", idle_s: 0}; input 204)
    std::function<bool(const Post &, int &status, QByteArray &body)> onPost;
    // takes held unanswered (a machine's launcher takes a second or two), answered by answerTakes()
    bool holdTakes = false;
    QList<QPointer<QTcpSocket>> heldTakes;
    void answerTakes(int status, const QByteArray &body) {
        for (const QPointer<QTcpSocket> &sock : std::exchange(heldTakes, {}))
            if (sock) {
                sock->write("HTTP/1.1 " + QByteArray::number(status) + " X\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size())
                            + "\r\nConnection: close\r\n\r\n" + body);
                sock->disconnectFromHost();
            }
    }
    QList<QJsonObject> inputs() const {
        QList<QJsonObject> out;
        for (const Post &p : posts)
            if (p.route == "input") out << p.body;
        return out;
    }
    // every input event sent, in order
    QList<QJsonObject> events() const {
        QList<QJsonObject> out;
        for (const QJsonObject &m : inputs())
            for (const QJsonValue &e : m.value("events").toArray()) out << e.toObject();
        return out;
    }
    void answerPost(QTcpSocket *sock, const QByteArray &head, const QByteArray &body) {
        const QByteArray line = head.left(head.indexOf("\r\n"));
        Post p{line.contains("/browser/control") ? "control" : "input", QJsonDocument::fromJson(body).object(), head};
        posts << p;
        if (holdTakes && p.route == "control" && p.body.value("action") == "take") {
            heldTakes << sock;
            return;
        }
        int st = p.route == "input" ? 204 : 200;
        QByteArray out;
        if (!onPost || !onPost(p, st, out)) {
            if (p.route == "control")
                out = p.body.value("action") == "take" ? R"({"control":"tok-1","idle_s":300})" : R"({"control":"","idle_s":0})";
        }
        sock->write("HTTP/1.1 " + QByteArray::number(st) + " X\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(out.size())
                    + "\r\nConnection: close\r\n\r\n" + out);
        sock->disconnectFromHost();
    }
    ScreenServer() {
        server.listen(QHostAddress::LocalHost);
        QObject::connect(&server, &QTcpServer::newConnection, &server, [this] {
            while (QTcpSocket *sock = server.nextPendingConnection()) {
                auto buf = std::make_shared<QByteArray>();
                auto done = std::make_shared<bool>(false);
                QObject::connect(sock, &QTcpSocket::readyRead, sock, [this, sock, buf, done] {
                    if (*done)
                        return; // (answered already)
                    *buf += sock->readAll();
                    if (!buf->contains("\r\n\r\n"))
                        return;
                    const QByteArray line = buf->left(buf->indexOf("\r\n"));
                    if (line.startsWith("POST") && (line.contains("/resources/browser/control") || line.contains("/resources/browser/input"))) {
                        const int at = int(buf->indexOf("\r\n\r\n")) + 4;
                        const QByteArray head = buf->left(at);
                        static const QRegularExpression len("Content-Length: *(\\d+)", QRegularExpression::CaseInsensitiveOption);
                        const int want = len.match(QString::fromLatin1(head)).captured(1).toInt();
                        if (buf->size() - at < want)
                            return; // (the rest of its body)
                        *done = true;
                        heads << head;
                        answerPost(sock, head, buf->mid(at, want));
                        return;
                    }
                    *done = true;
                    heads << *buf;
                    if (!line.contains("/resources/android/screen") && !line.contains("/resources/browser/screen")) {
                        sock->write("HTTP/1.1 404 Not Found\r\nContent-Type: application/json\r\nContent-Length: 2\r\nConnection: close\r\n\r\n{}");
                        sock->disconnectFromHost();
                        return;
                    }
                    if (status != 200) {
                        const QByteArray body = QJsonDocument(QJsonObject{{"error", serverWords(status)}}).toJson(QJsonDocument::Compact);
                        sock->write("HTTP/1.1 " + QByteArray::number(status) + " No\r\nContent-Type: application/json\r\nContent-Length: " + QByteArray::number(body.size())
                                    + "\r\nConnection: close\r\n\r\n" + body);
                        sock->disconnectFromHost();
                        return;
                    }
                    sock->write("HTTP/1.1 200 OK\r\nContent-Type: application/vnd.switchboard.screen\r\nCache-Control: no-store\r\nConnection: close\r\n\r\n");
                    sock->flush();
                    streams << sock;
                    if (onOpen)
                        onOpen(sock);
                });
            }
        });
    }
    QString url() const { return "http://127.0.0.1:" + QString::number(server.serverPort()); }
    int open() const {
        int n = 0;
        for (const auto &s : streams)
            n += s && s->state() == QAbstractSocket::ConnectedState;
        return n;
    }
    QTcpSocket *last() const {
        for (int i = int(streams.size()) - 1; i >= 0; --i)
            if (streams[i] && streams[i]->state() == QAbstractSocket::ConnectedState)
                return streams[i];
        return nullptr;
    }
    // bytes to the newest open stream, in pieces of `piece` bytes, each flushed on its own
    static void send(QTcpSocket *s, const QByteArray &bytes, int piece = 0) {
        if (!s)
            return;
        if (piece <= 0)
            piece = int(bytes.size());
        for (qsizetype at = 0; at < bytes.size(); at += piece) {
            s->write(bytes.mid(at, piece));
            s->flush();
            QCoreApplication::processEvents();
        }
    }
};

// A theme in Omarchy's light palette, for the pictures (QmlHarness's own follows this computer's).
struct LightTheme {
    QTemporaryDir dir;
    std::unique_ptr<Theme> theme;
    explicit LightTheme(const QString &look = "light") {
        QDir(dir.path()).mkpath("theme");
        QFile colors(dir.path() + "/theme/colors.toml");
        if (colors.open(QIODevice::WriteOnly))
            colors.write(paletteToml(look));
        colors.close();
        theme = std::make_unique<Theme>(dir.path());
    }
};
// The chat's thread event the server sends when its resources summary changes: the chat as the
// app has it, with that summary (absent when none).
inline QVariantMap threadEv(const QVariantMap &chat, const QVariantList &summary) {
    QVariantMap t = chat;
    t.remove("resources");
    if (!summary.isEmpty())
        t.insert("resources", summary);
    return {{"type", "thread"}, {"thread_id", t.value("id")}, {"project_id", t.value("project_id")}, {"payload", t}};
}
inline QVariantList sum1(const char *state) { return {QVariantMap{{"kind", "docker"}, {"state", state}}}; }
