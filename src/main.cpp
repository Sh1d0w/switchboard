// switchboard — the desktop app for Switchboard: chat with agents on any model,
// watch the orchestrator and its helpers, and keep project memory and artifacts.

#include <cstdio>
#include <cstring>

#include <QDir>
#include <QGuiApplication>
#include <QIcon>
#include <QImageReader>
#include <QQmlApplicationEngine>
#include <QQmlContext>
#include <QQuickStyle>
#include <QTimer>
#include <QtWebEngineQuick>
#include <QUrl>
#include <QWindow>

#include "backend.h"
#include "blobplayer.h"
#include "clipboard.h"
#include "hostsetup.h"
#include "hexcolors.h"
#include "iconprovider.h"
#include "chatmodel.h"
#include "devicescreen.h"
#include "diffmodel.h"
#include "markdown.h"
#include "keyedmodel.h"
#include "mentions.h"
#include "motion.h"
#include "netguard.h"
#include "notifier.h"
#include "prefs.h"
#include "previewsandbox.h"
#include "schedule.h"
#include "scrolling.h"
#include "soundchime.h"
#include "swbctl.h"
#include "appfont.h"
#include "theme.h"
#include "tip.h"
#include "translator.h"

int main(int argc, char *argv[]) {
    // `switchboard --version`: this build's version (scripts/version.sh), before any of Qt
    // starts, so it needs no display (the release workflow checks the package with it)
    if (argc == 2 && std::strcmp(argv[1], "--version") == 0) {
        std::printf("%s\n", SB_VERSION);
        return 0;
    }
    PreviewSandbox::registerScheme(); // for sandboxed HTML and diagram previews; both must precede the app
    QtWebEngineQuick::initialize();
    QQuickWindow::setDefaultAlphaBuffer(true); // (the sidebar can let the desktop through: Main.qml)
    QGuiApplication app(argc, argv);
    // ~/.config/switchboard/switchboard.conf; before anything reads QSettings (Backend does)
    Prefs::setNames();
    app.setApplicationVersion(QStringLiteral(SB_VERSION));
    // (first of its handlers: swbctl runs get up to 3 s to clean up, with no frozen window meanwhile)
    QObject::connect(&app, &QCoreApplication::aboutToQuit, &app, [] {
        for (QWindow *w : QGuiApplication::topLevelWindows())
            w->hide();
    });

    // Matches the window to switchboard.desktop, so the compositor (Wayland app_id)
    // and the launcher pick up the installed icon; the bundled copy of that same icon
    // (pkgbuild/switchboard.svg) when it isn't installed, as when run from a build.
    app.setDesktopFileName("switchboard");
    app.setWindowIcon(QIcon::fromTheme("switchboard", QIcon(QStringLiteral(":/switchboard.svg"))));

    QImageReader::setAllocationLimit(512); // MB (Qt's 256 refuses a 100 megapixel photo or a 9000 px square)

    // Material, with the app's own ToolTip over it (src/style/ToolTip.qml, for the context gauge's panel: the rest is Tip)
    QQuickStyle::setStyle("SwitchboardStyle");
    QQuickStyle::setFallbackStyle("Material");
    useAppFont(app);
    Scrolling::apply(); // a larger mouse-wheel step (before any view is made)

    // Installed before anything is translated, and every qsTr() binding is
    // re-evaluated when the Omarchy language changes.
    Translator translator;
    app.installTranslator(&translator);

    Theme theme;
    MotionPreference motion(QDBusConnection::sessionBus());
    QObject::connect(&motion, &MotionPreference::changed, &theme, &Theme::setReducedMotion);

    // This machine's server, unless the user connected the app to another one
    // (Backend::connectTo saves that choice).
    // SB_ADDR (development) points at another daemon.
    Backend backend(qEnvironmentVariable("SB_ADDR", Backend::chosenServer().url));

    qmlRegisterUncreatableType<ChatModel>("Switchboard", 1, 0, "ChatModel", "provided by backend");
    qmlRegisterUncreatableType<ThreadModel>("Switchboard", 1, 0, "ThreadModel", "provided by backend");
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel"); // a file's diff, for review comments
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel"); // lists that keep their rows while their data is rebuilt
    qmlRegisterType<Mentions>("Switchboard", 1, 0, "Mentions");   // @model tokens in the composer and the transcript
    qmlRegisterType<DeviceScreen>("Switchboard", 1, 0, "DeviceScreen"); // an Android device's live screen (view only)
    qmlRegisterType<BlobPlayer>("Switchboard", 1, 0, "BlobPlayer"); // a video that plays while it downloads
    Tip::registerType(); // the tooltips (tip.h)
    HexColorTools::registerType(); // the colour picker's and the swatches' rules (hexcolors.h)

    // Objects QML uses are declared before the engine, so they outlive it.
    Markdown markdown(&theme);
    PreviewSandbox preview;
    preview.setMediaFetch([&backend](const QString &path, const QByteArray &range, QObject *ctx, auto done) { backend.fetchMedia(path, range, ctx, std::move(done)); });
    Schedule schedule; // the automations editor's timetable logic
    Clipboard clipboard;
    CanvasExport canvasExport;

    // All QML network access (images, markdown resources) may reach only the daemon, and its
    // blob loads carry this app's device token (blobs are device-scope on a hardened server).
    // Declared before the engine so it outlives it.
    GuardedNetworkFactory netFactory([&backend] { return backend.origin(); }, [&backend] { return backend.blobToken(); });
    QObject::connect(&backend, &Backend::meshLost, &backend, [&netFactory] { netFactory.dropAll(); });
    Swbctl *swbctl = Swbctl::shared(); // the swbctl this app pins (Backend and HostSetup run it)
    HostSetup hostSetup; // setting up a server or machine over SSH (outlives the QML)
    // Desktop notifications and the chime for what agents need (Settings → Notifications)
    DBusNotifications notifications;
    SoundChime chime;
    Notifier notifier(&backend, &notifications, &chime);
    QQmlApplicationEngine engine;
    engine.addImageProvider("icon", new IconProvider); // image://icon/<name>/<colour>
    engine.addImageProvider("swatch", new SwatchProvider); // image://swatch/<colour>/<border>: hex colours' swatches
    engine.setNetworkAccessManagerFactory(&netFactory);
    QObject::connect(&translator, &Translator::changed, &engine, &QQmlEngine::retranslate);
    engine.rootContext()->setContextProperty("translator", &translator);
    engine.rootContext()->setContextProperty("theme", &theme);
    engine.rootContext()->setContextProperty("backend", &backend);
    engine.rootContext()->setContextProperty("hostSetup", &hostSetup);
    engine.rootContext()->setContextProperty("swbctl", swbctl);
    engine.rootContext()->setContextProperty("markdown", &markdown);
    // chat ids in agents' prose link to the chat, by its title (Markdown::linkChats)
    QObject::connect(&backend, &Backend::threadsChanged, &markdown, [&] { markdown.setChatTitles(backend.chatTitles()); });
    engine.rootContext()->setContextProperty("preview", &preview);
    engine.rootContext()->setContextProperty("schedule", &schedule);
    engine.rootContext()->setContextProperty("clipboard", &clipboard);
    engine.rootContext()->setContextProperty("canvasExport", &canvasExport);
    engine.rootContext()->setContextProperty("notifier", &notifier);
    // Backend::request() hands JSON to QML callbacks through this engine.
    backend.setEngine(&engine);
    // /whoami goes before the window's own loads (Settings' panes load as they're made): they
    // wait for its answer, so nothing reaches a server this app can't work with
    if (Backend::setupDone()) // otherwise the welcome screen asks where the control plane runs
        backend.refresh();
    engine.load(QUrl("qrc:/Main.qml"));
    if (engine.rootObjects().isEmpty())
        return 1;
    notifier.setWindow(qobject_cast<QWindow *>(engine.rootObjects().first())); // (a click brings it forward)
    // The previews' web profile takes about a third of a second to make, on this thread: made
    // while the app sits idle after it starts, not when the first artifact is clicked (the
    // first open took 0.6 s instead of a few ms).
    QTimer::singleShot(2500, &preview, [&preview] { (void)preview.profile(); });

    return app.exec();
}
