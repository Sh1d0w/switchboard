QT += core gui network qml quick quickcontrols2 multimedia webenginequick

CONFIG += c++17 release
TARGET = switchboard
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/hostsetup.h \
    src/chatmodel.h \
    src/markdown.h \
    src/netguard.h \
    src/previewsandbox.h \
    src/threadmodel.h \
    src/theme.h \
    src/translator.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/hostsetup.cpp \
    src/chatmodel.cpp \
    src/markdown.cpp \
    src/previewsandbox.cpp \
    src/threadmodel.cpp \
    src/theme.cpp \
    src/translator.cpp

RESOURCES += src/resources.qrc src/preview/preview.qrc
