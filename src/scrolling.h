#pragma once

#include <QGuiApplication>
#include <QStyleHints>

// How far a mouse wheel's notch scrolls, app-wide: 5 lines (120 px in a ListView or
// Flickable) rather than the platform's usual 3 (72 px), which would make long chats
// hundreds of notches. The chat transcript's wheel no longer scrolls this way:
// ChatPane.qml's WheelHandler handles it, writing contentY directly. Every other view
// still uses Qt's native wheel handling, scaled by this (Qt 6.8's Flickable also scales
// a touchpad's steps by it).
// Set before any view is made (a Flickable reads it when created).
namespace Scrolling {
constexpr int WheelLines = 5;
inline void apply() { QGuiApplication::styleHints()->setWheelScrollLines(WheelLines); }
} // namespace Scrolling
