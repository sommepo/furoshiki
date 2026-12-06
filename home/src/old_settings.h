// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// One-time import of settings from legacy standalone reader apps (docs/one-program.md, "Settings").
// On first startup, any emulator setting that differs from its emulator default and maps to a
// Furoshiki setting is copied into that console's layer unless already set; legacy files are
// ignored thereafter.

#include <QList>
#include <QString>

namespace Home {

class PlaySettings;

namespace OldSettings {

/// A console's setting as the program keeps it ("ps1", "picture.resolution", "3").
struct Value {
    QString console;
    QString key;
    QString value;
};

/// An old app's settings file that is there.
struct Source {
    QString console; ///< "ps1"
    QString app;     ///< "station-reader"
    QString file;
};

/// Locates existing settings files from legacy reader apps: on Windows, sibling portable folders
/// (StationReader\settings.ini, FlycastReader\emu.cfg, PPSSPPReader\memstick\PSP\SYSTEM\ppsspp.ini)
/// or standard per-user app data directories; on Linux, standard per-user config directories.
[[nodiscard]] QList<Source> Sources(const QString& program_folder);

/// What a file's text holds that differs from its emulator's defaults, as the program's
/// settings. DuckStation's settings.ini (Station Reader), Flycast's emu.cfg, PPSSPP's
/// ppsspp.ini.
[[nodiscard]] QList<Value> FromStation(const QString& text);
[[nodiscard]] QList<Value> FromFlycast(const QString& text);
[[nodiscard]] QList<Value> FromPpsspp(const QString& text);
[[nodiscard]] QList<Value> Read(const Source& source);

/// The first time only (the settings remember it): every source read into the consoles'
/// layers, where the console has no value of its own yet, and the settings saved. Returns
/// what was taken (nothing after the first time).
QList<Value> ReadOnce(PlaySettings& settings, const QString& program_folder);

} // namespace OldSettings
} // namespace Home
