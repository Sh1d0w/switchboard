#pragma once

// Where the app keeps its small preferences (QSettings): ~/.config/switchboard/switchboard.conf,
// next to the server choice files (server, local) in the same directory.
namespace Prefs {

inline constexpr const char *Organization = "switchboard";
inline constexpr const char *Application = "switchboard";
// Builds that set no organization name kept them in ~/.config/Unknown Organization/switchboard.conf.
inline constexpr const char *LegacyOrganization = "Unknown Organization";

// Names the app, which places its QSettings file. Called before anything uses QSettings.
void setNames();

// Once: when the preferences file is still empty and the old one exists, copies every key
// from the old one and marks it done. Returns whether it copied anything. The old file stays.
// Also removes the old attachment cache (~/.cache/switchboard/attachments: copies only).
// TODO(after one release): remove this and the old file (~/.config/Unknown Organization/switchboard.conf).
bool migrateLegacy();

} // namespace Prefs
