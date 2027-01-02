QT += core gui network qml quick quickcontrols2 testlib webenginequick svg dbus multimedia pdf pdfquick
CONFIG += c++17 testcase precompile_header
PRECOMPILED_HEADER = harness.h # (a test file builds in 2-6 s with it)
TARGET = switchboard_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += harness.h switchboard_tests.h ../src/iconprovider.h ../src/loopbackauth.h ../src/backend.h ../src/blobparts.h ../src/blobplayer.h ../src/canvasexport.h ../src/clipboard.h ../src/highlighter.h ../src/hostsetup.h ../src/chatmodel.h ../src/browsercontrol.h ../src/devicescreen.h ../src/diffmodel.h ../src/hexcolors.h ../src/markdown.h ../src/mentions.h ../src/modelnames.h ../src/motion.h ../src/netguard.h ../src/notifier.h ../src/posterimage.h ../src/prefs.h ../src/previewsandbox.h ../src/schedule.h ../src/scrolling.h ../src/semver.h ../src/soundchime.h ../src/swbctl.h ../src/theme.h ../src/threadmodel.h ../src/tip.h ../src/translator.h ../src/keyedmodel.h ../src/downloads.h ../src/uploads.h ../src/videoreview.h
SOURCES += switchboard_tests.cpp artifactrefs_tests.cpp artifacts_tests.cpp automations_tests.cpp browser_tests.cpp canvas_tests.cpp composer_tests.cpp connections_tests.cpp dashboard_tests.cpp deviceauth_tests.cpp devices_tests.cpp documents_tests.cpp downloads_tests.cpp gauge_tests.cpp header_tests.cpp hexcolors_tests.cpp history_tests.cpp look_tests.cpp machines_tests.cpp markdown_tests.cpp media_tests.cpp mentions_tests.cpp modals_tests.cpp models_tests.cpp narration_tests.cpp notifications_tests.cpp operator_tests.cpp overview_tests.cpp preview_tests.cpp project_tests.cpp pulls_tests.cpp repos_tests.cpp resources_tests.cpp review_tests.cpp scrolling_tests.cpp settings_tests.cpp setup_tests.cpp shots_tests.cpp sidebar_tests.cpp skills_tests.cpp startup_tests.cpp tips_tests.cpp transcript_tests.cpp video_tests.cpp window_tests.cpp work_tests.cpp
SOURCES += ../src/iconprovider.cpp ../src/loopbackauth.cpp ../src/backend.cpp ../src/blobparts.cpp ../src/blobplayer.cpp ../src/canvasexport.cpp ../src/operator.cpp ../src/resourcestore.cpp ../src/workall.cpp ../src/highlighter.cpp ../src/hostsetup.cpp ../src/chatmodel.cpp ../src/browsercontrol.cpp ../src/devicescreen.cpp ../src/diffmodel.cpp ../src/hexcolors.cpp ../src/markdown.cpp ../src/mentions.cpp ../src/modelnames.cpp ../src/motion.cpp ../src/notifier.cpp ../src/posterimage.cpp ../src/prefs.cpp ../src/previewsandbox.cpp ../src/schedule.cpp ../src/scrolling.cpp ../src/semver.cpp ../src/soundchime.cpp ../src/swbctl.cpp ../src/theme.cpp ../src/threadmodel.cpp ../src/tip.cpp ../src/translator.cpp ../src/downloads.cpp ../src/uploads.cpp ../src/videoreview.cpp

RESOURCES += ../src/icons/icons.qrc ../src/resources.qrc ../src/preview/preview.qrc

# the contract fixtures vendored from swbctl's release (bin/bump-swbctl): compat.json, the setup
# protocol's goldens, diff-lines.json
DEFINES += FIXTURES=\\\"$$PWD/fixtures\\\"
DEFINES += VIDEO_NOTES=\\\"$$PWD/video-notes\\\"
DEFINES += MENTIONS_TABLE=\\\"$$PWD/mentions/mentions.json\\\"

# the app's version in tests: the one the fixtures' server runs ("dev", the default, hides the
# update banner), so the banner shows where a test sets another server version. In version.h,
# as the app's build does (switchboard.pro): what includes it is rebuilt when it changes.
VERSION_LINE = "$${LITERAL_HASH}define SB_VERSION \"1.0.0\""
!equals(VERSION_LINE, $$cat($$OUT_PWD/version.h, lines)): write_file($$OUT_PWD/version.h, VERSION_LINE)
INCLUDEPATH += $$OUT_PWD

# The tests build without optimizing: at -O2 the test files take minutes instead of seconds.
# The code under test is the same source; nothing in it depends on the optimizer.
CONFIG -= optimize_full
QMAKE_CXXFLAGS_RELEASE -= -O2 -O3
QMAKE_CXXFLAGS_RELEASE += -O0
