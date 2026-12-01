#pragma once

#include <QGuiApplication>
#include <QStyleHints>

// How far a mouse wheel's notch scrolls, app-wide: 5 lines (120 px in a ListView or
// Flickable) rather than the platform's usual 3 (72 px), which made a long chat many hundreds
// of notches long. Qt's own wheel handling stays (it sets `moving`, which the chat's
// stick-to-end logic relies on). Qt 6.8's Flickable scales a touchpad's steps by it too.
// Set before any view is made (a Flickable reads it when created).
namespace Scrolling {
constexpr int WheelLines = 5;
inline void apply() { QGuiApplication::styleHints()->setWheelScrollLines(WheelLines); }
} // namespace Scrolling
