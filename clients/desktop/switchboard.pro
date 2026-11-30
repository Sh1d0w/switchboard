QT += core gui network qml quick quickcontrols2 multimedia webenginequick svg

CONFIG += c++17 release
# this build's version (the server it carries is the same one), in version.h: rewritten only
# when it changes, so what includes it is rebuilt then
SB_VERSION = $$system($$PWD/../../scripts/version.sh)
VERSION_LINE = "$${LITERAL_HASH}define SB_VERSION \"$$SB_VERSION\""
!equals(VERSION_LINE, $$cat($$OUT_PWD/version.h, lines)): write_file($$OUT_PWD/version.h, VERSION_LINE)
INCLUDEPATH += $$OUT_PWD
TARGET = switchboard
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/clipboard.h \
    src/highlighter.h \
    src/hostsetup.h \
    src/iconprovider.h \
    src/loopbackauth.h \
    src/chatmodel.h \
    src/diffmodel.h \
    src/markdown.h \
    src/mentions.h \
    src/netguard.h \
    src/prefs.h \
    src/previewsandbox.h \
    src/schedule.h \
    src/threadmodel.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/highlighter.cpp \
    src/hostsetup.cpp \
    src/iconprovider.cpp \
    src/loopbackauth.cpp \
    src/chatmodel.cpp \
    src/diffmodel.cpp \
    src/markdown.cpp \
    src/mentions.cpp \
    src/prefs.cpp \
    src/previewsandbox.cpp \
    src/schedule.cpp \
    src/threadmodel.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc src/preview/preview.qrc src/icons/icons.qrc
