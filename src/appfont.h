#pragma once

#include <QFont>
#include <QFontDatabase>
#include <QGuiApplication>

// The app's own typeface, Inter (src/fonts), so its text looks the same on every desktop; the
// system's fonts still stand in for the letters it lacks.
inline void useAppFont(QGuiApplication &app) {
    const auto families = QFontDatabase::applicationFontFamilies(QFontDatabase::addApplicationFont(QStringLiteral(":/fonts/InterVariable.ttf")));
    if (families.isEmpty())
        return;
    QFont font = app.font();
    font.setFamily(families.first());
    app.setFont(font);
}
