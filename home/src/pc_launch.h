// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A PC title started from the library, as a core's game is (the maintainer, 2026-12-03: "parity
// with pc ver and other furoshiki games", and Gaming Mode on the Steam Deck, where only the app in
// front shows and nothing else can start the game). Choosing a title read by a hook starts its
// program when it is not running: on Windows the program itself, on Linux through Proton (the
// newest found, else GE-Proton fetched into the shared folder, hook_fetch.h's "proton") in a
// prefix of Furoshiki's own, in Japanese. The program's file is the title's `path` where that is a
// file here; it is learnt from the running program, looked for by name in the game folders, or
// chosen by the user.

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

/// A path as this system has it: on Linux a Windows path of Wine's drive Z: ("Z:\home\…") is the
/// Linux path it stands for; anything else as it is.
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
    QString with;     ///< What runs it, for the user: "GE-Proton11-16"; empty: itself
    QString log;      ///< Where its output goes
};

/// The plan for `file`; nullopt with `error` said where there is no way (Linux: no Proton).
[[nodiscard]] std::optional<Plan> PlanFor(const QString& file, const QString& shared, const QString& home,
                                          const QProcessEnvironment& from, QString& error);
/// Starts it, outliving the program. False with `error` said.
bool Start(const Plan& plan, QString& error);

} // namespace Home::PcLaunch
