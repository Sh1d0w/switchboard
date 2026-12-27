QT += core gui network qml quick quickcontrols2 testlib webenginequick svg dbus multimedia pdf pdfquick
CONFIG += c++17 testcase
TARGET = switchboard_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/iconprovider.h ../src/loopbackauth.h ../src/backend.h ../src/clipboard.h ../src/highlighter.h ../src/hostsetup.h ../src/chatmodel.h ../src/browsercontrol.h ../src/devicescreen.h ../src/diffmodel.h ../src/hexcolors.h ../src/markdown.h ../src/mentions.h ../src/modelnames.h ../src/netguard.h ../src/notifier.h ../src/posterimage.h ../src/prefs.h ../src/previewsandbox.h ../src/schedule.h ../src/scrolling.h ../src/semver.h ../src/soundchime.h ../src/swbctl.h ../src/theme.h ../src/threadmodel.h ../src/tip.h ../src/translator.h ../src/keyedmodel.h ../src/uploads.h ../src/videoreview.h
SOURCES += switchboard_tests.cpp ../src/iconprovider.cpp ../src/loopbackauth.cpp ../src/backend.cpp ../src/operator.cpp ../src/resourcestore.cpp ../src/workall.cpp ../src/highlighter.cpp ../src/hostsetup.cpp ../src/chatmodel.cpp ../src/browsercontrol.cpp ../src/devicescreen.cpp ../src/diffmodel.cpp ../src/hexcolors.cpp ../src/markdown.cpp ../src/mentions.cpp ../src/modelnames.cpp ../src/notifier.cpp ../src/posterimage.cpp ../src/prefs.cpp ../src/previewsandbox.cpp ../src/schedule.cpp ../src/scrolling.cpp ../src/semver.cpp ../src/soundchime.cpp ../src/swbctl.cpp ../src/theme.cpp ../src/threadmodel.cpp ../src/tip.cpp ../src/translator.cpp ../src/uploads.cpp ../src/videoreview.cpp

RESOURCES += ../src/icons/icons.qrc ../src/resources.qrc ../src/preview/preview.qrc

# the contract fixtures vendored from swbctl's release (bin/bump-swbctl): compat.json, the setup
# protocol's goldens, diff-lines.json
DEFINES += FIXTURES=\\\"$$PWD/fixtures\\\"
DEFINES += VIDEO_NOTES=\\\"$$PWD/video-notes\\\"

# the app's version in tests: the one the fixtures' server runs ("dev", the default, hides the
# update banner), so the banner shows where a test sets another server version. In version.h,
# as the app's build does (switchboard.pro): what includes it is rebuilt when it changes.
VERSION_LINE = "$${LITERAL_HASH}define SB_VERSION \"1.0.0\""
!equals(VERSION_LINE, $$cat($$OUT_PWD/version.h, lines)): write_file($$OUT_PWD/version.h, VERSION_LINE)
INCLUDEPATH += $$OUT_PWD

# The tests build without optimizing: switchboard_tests.cpp is one large file, and at -O2 it
# alone takes about 4 minutes on one core (23 s without). The code under test is the same
# source; nothing in it depends on the optimizer.
CONFIG -= optimize_full
QMAKE_CXXFLAGS_RELEASE -= -O2 -O3
QMAKE_CXXFLAGS_RELEASE += -O0
