QT += core gui network qml quick quickcontrols2 testlib webenginequick svg
CONFIG += c++17 testcase
TARGET = switchboard_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/iconprovider.h ../src/loopbackauth.h ../src/backend.h ../src/clipboard.h ../src/highlighter.h ../src/hostsetup.h ../src/chatmodel.h ../src/diffmodel.h ../src/markdown.h ../src/mentions.h ../src/netguard.h ../src/prefs.h ../src/previewsandbox.h ../src/qrcode.h ../src/schedule.h ../src/scrolling.h ../src/theme.h ../src/threadmodel.h ../src/translator.h
SOURCES += switchboard_tests.cpp ../src/iconprovider.cpp ../src/loopbackauth.cpp ../src/backend.cpp ../src/highlighter.cpp ../src/hostsetup.cpp ../src/chatmodel.cpp ../src/diffmodel.cpp ../src/markdown.cpp ../src/mentions.cpp ../src/prefs.cpp ../src/previewsandbox.cpp ../src/qrcode.cpp ../src/schedule.cpp ../src/theme.cpp ../src/threadmodel.cpp ../src/translator.cpp

RESOURCES += ../src/icons/icons.qrc ../src/resources.qrc

# the repository, for fixtures shared with the server's tests
DEFINES += REPO_ROOT=\\\"$$PWD/../../..\\\"

# the app's version in tests: the one the fixtures' server runs ("dev", the default, hides the
# update banner), so the banner shows where a test sets another server version. In version.h,
# as the app's build does (switchboard.pro): what includes it is rebuilt when it changes.
VERSION_LINE = "$${LITERAL_HASH}define SB_VERSION \"0.1.0.r1.gabc\""
!equals(VERSION_LINE, $$cat($$OUT_PWD/version.h, lines)): write_file($$OUT_PWD/version.h, VERSION_LINE)
INCLUDEPATH += $$OUT_PWD
