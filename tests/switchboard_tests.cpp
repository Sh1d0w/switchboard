#include "switchboard_tests.h"

// The QML types the app registers (main.cpp): once, for every test.
void SwitchboardTests::initTestCase() {
    // (as the app does; once for all: WebEngine keeps the first value it reads)
    QGuiApplication::styleHints()->setWheelScrollLines(Scrolling::WheelLines);
    qmlRegisterType<DiffModel>("Switchboard", 1, 0, "DiffModel");
    qmlRegisterType<Mentions>("Switchboard", 1, 0, "Mentions");
    qmlRegisterType<KeyedModel>("Switchboard", 1, 0, "KeyedModel");
    qmlRegisterType<DeviceScreen>("Switchboard", 1, 0, "DeviceScreen");
    qmlRegisterType<BlobPlayer>("Switchboard", 1, 0, "BlobPlayer");
    HexColorTools::registerType();
    Tip::registerType();
    // Nothing reaches GitHub, a browser or the user's data: a stand-in swbctl (the shared
    // Swbctl reads SB_SWBCTL when it's made), links caught here, data in a temporary home
    QVERIFY(m_data.isValid() && m_swbctlDir.isValid() && m_cfg.isValid() && m_cache.isValid());
    qputenv("XDG_DATA_HOME", m_data.path().toUtf8());
    // (compiled QML stays shared: Qt writes those files whole)
    if (qEnvironmentVariableIsEmpty("QML_DISK_CACHE_PATH"))
        qputenv("QML_DISK_CACHE_PATH", (QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/qmlcache").toUtf8());
    qputenv("XDG_CACHE_HOME", m_cache.path().toUtf8());
    // (every Backend the suite constructs loads a device token: pointed at the real one, a
    // parse failure there would rename the developer's file to .corrupt)
    qputenv("XDG_CONFIG_HOME", m_cfg.path().toUtf8());
    writeFile(m_swbctlDir.path() + "/golden", "");
    qputenv("SB_SWBCTL", fakeSwbctl(m_swbctlDir.path()).toUtf8());
    qunsetenv("SB_SWBCTL_LOCK");
    qunsetenv("SB_RELEASE_TEST_URL");
    for (const char *scheme : {"http", "https"})
        QDesktopServices::setUrlHandler(scheme, this, "opened");
    QVERIFY(Swbctl::shared()->program().isEmpty() && Swbctl::managedDir().startsWith(m_data.path()));
}

// QTEST_MAIN, with the web engine set up as the app does (main.cpp): the preview sandbox's
// scheme and WebEngine must both precede the application object.
// The harnesses draw with the software renderer (SB_SHOTS_GPU: the platform's), chosen before
// WebEngine sets up the scene graph. Chromium's own sandbox can't run as root (containers).
int main(int argc, char *argv[]) {
    if (qEnvironmentVariableIsEmpty("SB_SHOTS_GPU"))
        QQuickWindow::setGraphicsApi(QSGRendererInterface::Software);
#ifdef Q_OS_UNIX
    if (geteuid() == 0 && qEnvironmentVariableIsEmpty("QTWEBENGINE_DISABLE_SANDBOX"))
        qputenv("QTWEBENGINE_DISABLE_SANDBOX", "1");
#endif
    PreviewSandbox::registerScheme();
    QtWebEngineQuick::initialize();
    QGuiApplication app(argc, argv);
    app.setAttribute(Qt::AA_Use96Dpi, true);
    useAppFont(app);
    SwitchboardTests tc;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&tc, argc, argv);
}
