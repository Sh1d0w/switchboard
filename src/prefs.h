#pragma once

// Where the app keeps its small preferences (QSettings): ~/.config/switchboard/switchboard.conf,
// next to the server choice files (server, local) in the same directory.
namespace Prefs {

inline constexpr const char *Organization = "switchboard";
inline constexpr const char *Application = "switchboard";

// Names the app, which places its QSettings file. Called before anything uses QSettings.
void setNames();

} // namespace Prefs
