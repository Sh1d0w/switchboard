QT += core gui network qml quick quickcontrols2 multimedia webenginequick svg dbus pdf pdfquick

CONFIG += c++17 release
# this build's version (scripts/version.sh, from this repository's tags), in version.h: rewritten only
# when it changes, so what includes it is rebuilt then. Written now (qmake stops here when
# scripts/version.sh fails, with its hint) and again by every make, before anything compiles:
# version.h is a target of its own that always runs, so a build that doesn't rerun qmake (an
# IDE's) still picks up a new commit.
!system($$shell_quote($$PWD/bin/version-h) $$shell_quote($$OUT_PWD/version.h)): \
    error("scripts/version.sh failed: no version for this build (see its message above)")
version_h.target = version.h
version_h.commands = $$shell_quote($$PWD/bin/version-h) $$shell_quote($$OUT_PWD/version.h)
version_h.depends = FORCE
QMAKE_EXTRA_TARGETS += version_h
PRE_TARGETDEPS += version.h
INCLUDEPATH += $$OUT_PWD
TARGET = switchboard
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/blobparts.h \
    src/blobplayer.h \
    src/canvasexport.h \
    src/clipboard.h \
    src/highlighter.h \
    src/hostsetup.h \
    src/iconprovider.h \
    src/loopbackauth.h \
    src/chatmodel.h \
    src/browsercontrol.h \
    src/devicescreen.h \
    src/diffmodel.h \
    src/devicetoken.h \
    src/hexcolors.h \
    src/markdown.h \
    src/mentions.h \
    src/modelnames.h \
    src/motion.h \
    src/netguard.h \
    src/notifier.h \
    src/posterimage.h \
    src/prefs.h \
    src/previewsandbox.h \
    src/schedule.h \
    src/scrolling.h \
    src/semver.h \
    src/soundchime.h \
    src/swbctl.h \
    src/threadmodel.h \
    src/keyedmodel.h \
    src/theme.h \
    src/tip.h \
    src/translator.h \
    src/downloads.h \
    src/uploads.h \
    src/videoreview.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/blobparts.cpp \
    src/blobplayer.cpp \
    src/canvasexport.cpp \
    src/operator.cpp \
    src/resourcestore.cpp \
    src/workall.cpp \
    src/highlighter.cpp \
    src/hostsetup.cpp \
    src/iconprovider.cpp \
    src/loopbackauth.cpp \
    src/chatmodel.cpp \
    src/browsercontrol.cpp \
    src/scrolling.cpp \
    src/devicescreen.cpp \
    src/diffmodel.cpp \
    src/hexcolors.cpp \
    src/markdown.cpp \
    src/mentions.cpp \
    src/modelnames.cpp \
    src/motion.cpp \
    src/notifier.cpp \
    src/posterimage.cpp \
    src/prefs.cpp \
    src/previewsandbox.cpp \
    src/schedule.cpp \
    src/semver.cpp \
    src/soundchime.cpp \
    src/swbctl.cpp \
    src/threadmodel.cpp \
    src/theme.cpp \
    src/tip.cpp \
    src/translator.cpp \
    src/downloads.cpp \
    src/uploads.cpp \
    src/videoreview.cpp

RESOURCES += src/resources.qrc src/preview/preview.qrc src/icons/icons.qrc
