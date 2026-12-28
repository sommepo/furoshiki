// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The programs running on this computer that a hook could be started against:
// on Windows each program with a window, by its window's title; on Linux this user's processes,
// each with the title of its window on the X display where it has one (x11_windows.h). A Windows program that Wine or Proton runs on Linux
// (the Steam Deck) is listed under its Windows name, "game.exe", so that a title finds it as it
// does on Windows. READER_HOME_FAKE_PROGRAMS stands in
// for them in tests and pictures: "PID|name|window title" separated by ";", a PID of "?" meaning
// the real process of that name, left out while none runs.

#include <functional>
#include <optional>
#include <QList>
#include <QObject>
#include <QString>

namespace Home::Hooks {

struct Program {
    qint64 pid{};
    QString name;   ///< Its program file's name: "game.exe"
    QString path;
    QString window; ///< Its window's title, where it has one
    bool is32{};    ///< A 32-bit program on a 64-bit system: the engine must be of its size
    bool wine{};    ///< Linux: a Windows program that Wine or Proton runs (WineOf has the rest)
};

/// What an engine needs to be started beside a Windows program that Wine or Proton runs: the same
/// Wine, the same prefix, the same environment.
struct WineProcess {
    QString name;            ///< The program's Windows name: "game.exe"
    QString loader;          ///< The Wine that runs it: another program is started with it
    QString prefix;          ///< Its prefix, where its environment names one
    QStringList environment; ///< Its whole environment, "NAME=value" each
};

/// A window of the display, as much of it as says whose it is (Linux: x11_windows.h).
struct WindowOf {
    QString title;
    QString program; ///< The name the window carries: under Wine the program file, "game.exe"
    qint64 pid{};    ///< The process the window names; 0 where it names none
};

[[nodiscard]] QList<Program> Programs();
/// The same, listed beside the window's thread (it looks at every process) and handed to `done` on
/// this one, unless `owner` is gone by then. Whoever asks while a list is being made is handed
/// that one.
void ProgramsAside(QObject* owner, std::function<void(const QList<Program>&)> done);
/// Gives each program its window's title, the windows in front first (Linux, where a process
/// list has no titles). A window named by a Windows program ("game.exe") is given to the Wine
/// program of that name, the one of its process number where several run: inside Steam's
/// container a game counts its processes differently from the system, so the number alone
/// would name a stranger. Any other window goes to the process it names; a Wine program's only
/// where the window is Proton's "steam_app_N" and the process was started as Steam's app N (looked
/// up in `proc`). A program keeps the first window it is given.
void GiveWindows(QList<Program>& programs, const QList<WindowOf>& windows, const QString& proc = QStringLiteral("/proc"));
/// As Programs() reads them on Linux, from a folder laid out as /proc (the tests': a made-up one).
[[nodiscard]] QList<Program> ProgramsIn(const QString& proc, qint64 self);
/// The process's Wine, when Wine or Proton runs it (Linux; none on Windows).
[[nodiscard]] std::optional<WineProcess> WineOf(qint64 pid, const QString& proc = QStringLiteral("/proc"));
/// The app Steam started a process as (Linux): the number after "AppId=" on the command line of
/// Steam's own launcher above it ("reaper SteamLaunch AppId=N -- ..."), for a game added to Steam
/// by hand too. 0 when Steam did not start it.
[[nodiscard]] quint32 SteamAppOf(qint64 pid, const QString& proc = QStringLiteral("/proc"));
/// The running program of that file name (as a title remembers it), the newest if several.
[[nodiscard]] std::optional<Program> ProgramNamed(const QString& name);
/// The same, of programs already listed.
[[nodiscard]] std::optional<Program> ProgramNamed(const QString& name, const QList<Program>& programs);
/// Whether the process is still there.
[[nodiscard]] bool Runs(qint64 pid);
/// The program a window of this computer is of (Windows::Entry's handle, else its title as a
/// program's window has it), from `programs`; empty when none is.
[[nodiscard]] Program ProgramOfWindow(const QList<Program>& programs, quintptr handle, const QString& title);

} // namespace Home::Hooks
