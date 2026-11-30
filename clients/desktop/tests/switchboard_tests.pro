QT += core gui network qml quick quickcontrols2 testlib webenginequick svg
CONFIG += c++17 testcase
TARGET = switchboard_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/iconprovider.h ../src/loopbackauth.h ../src/backend.h ../src/clipboard.h ../src/highlighter.h ../src/hostsetup.h ../src/chatmodel.h ../src/diffmodel.h ../src/markdown.h ../src/mentions.h ../src/netguard.h ../src/prefs.h ../src/previewsandbox.h ../src/schedule.h ../src/theme.h ../src/threadmodel.h
SOURCES += switchboard_tests.cpp ../src/iconprovider.cpp ../src/loopbackauth.cpp ../src/backend.cpp ../src/highlighter.cpp ../src/hostsetup.cpp ../src/chatmodel.cpp ../src/diffmodel.cpp ../src/markdown.cpp ../src/mentions.cpp ../src/prefs.cpp ../src/previewsandbox.cpp ../src/schedule.cpp ../src/theme.cpp ../src/threadmodel.cpp

RESOURCES += ../src/icons/icons.qrc ../src/resources.qrc

# the repository, for fixtures shared with the server's tests
DEFINES += REPO_ROOT=\\\"$$PWD/../../..\\\"
