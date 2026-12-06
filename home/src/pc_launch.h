// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Launches PC titles directly from the Furoshiki library, matching emulated console games and
// supporting Steam Deck Gaming Mode where no external launcher can run alongside. Selecting a
// hooked title starts its executable if not already running: directly on Windows, or via Proton
// on Linux (preferring the newest installed Proton, otherwise downloading GE-Proton into the
// shared folder) using a shared Japanese-locale prefix. The executable path comes from the saved
// title record, a running process, a scan of configured game folders, or a file picker prompt.

#include <optional>
#include <QProcessEnvironment>
#include <QString>
#include <QStringList>

namespace Home::PcLaunch {

/// GE-Proton fetched by Furoshiki: its release, and where it goes.
inline const QString ProtonRelease = QStringLiteral("GE-Proton11-16");
[[nodiscard]] QString PcFolder(const QString& shared);
[[nodiscard]] QString ProtonFolder(const QString& shared);
/// The prefix every PC game started here shares (Proton's compatdata: its pfx is inside).
[[nodiscard]] QString PrefixFolder(const QString& shared);

/// Linux: the file of a program that Wine runs as `name` ("Rance01.exe"), from the files the
/// process has mapped (Wine maps the program's own file); empty where none is.
[[nodiscard]] QString RunningFile(qint64 pid, const QString& name, const QString& proc = QStringLiteral("/proc"));

/// Converts a Wine Z: drive path ("Z:\home\…") to a native Linux path on non-Windows systems;
/// returns all other paths unchanged.
[[nodiscard]] QString LocalPath(const QString& path);

/// The program's file: `known` where it is a file here, else a file named `name` (any case) in
/// `folders`, each looked through to `depth` folders down; empty when none is.
[[nodiscard]] QString FindProgram(const QString& name, const QString& known, const QStringList& folders, int depth = 5);
/// Where to look for a PC game's program besides the game folders: ~/Games, the SD cards.
[[nodiscard]] QStringList UsualFolders(const QString& home);

/// Proton's `proton` scripts on this computer, the one to use first: FUROSHIKI_PROTON, then those
/// in the shared folder, then Steam's compatibility tools, then Steam's own Protons, each newest
/// first.
[[nodiscard]] QStringList Protons(const QString& shared, const QString& home);

/// How a program is started.
struct Plan {
    QString program;
    QStringList arguments;
    QString folder;   ///< Its working folder: the program's own
    QProcessEnvironment environment;
    QString with;     ///< Display name of the compatibility runner (e.g. "GE-Proton11-16"), or empty if launched directly
    QString log;      ///< Where its output goes
};

/// The plan for `file`; nullopt with `error` said where there is no way (Linux: no Proton).
[[nodiscard]] std::optional<Plan> PlanFor(const QString& file, const QString& shared, const QString& home,
                                          const QProcessEnvironment& from, QString& error);
/// Starts it, outliving the program. False with `error` said.
bool Start(const Plan& plan, QString& error);

} // namespace Home::PcLaunch
