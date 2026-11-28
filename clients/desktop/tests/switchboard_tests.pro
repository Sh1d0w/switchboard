QT += core gui network qml quick quickcontrols2 testlib
CONFIG += c++17 testcase
TARGET = switchboard_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += ../src/chatmodel.h ../src/theme.h ../src/threadmodel.h
SOURCES += switchboard_tests.cpp ../src/chatmodel.cpp ../src/theme.cpp ../src/threadmodel.cpp
