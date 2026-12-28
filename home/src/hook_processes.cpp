// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_processes.h"
#include "aside.h"

#include <algorithm>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#include <unistd.h>
#include "x11_windows.h"
#endif

namespace Home::Hooks {

namespace {
#ifdef _WIN32
struct Listing {
    QList<Program> programs;
    QHash<qint64, int> seen;
};

BOOL CALLBACK EachWindow(HWND window, LPARAM into) {
    auto& listing = *reinterpret_cast<Listing*>(into);
    if (!IsWindowVisible(window) || GetWindow(window, GW_OWNER) != nullptr || (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) != 0) {
        return TRUE;
    }
    wchar_t title[512] = {};
    if (GetWindowTextW(window, title, 511) <= 0) {
        return TRUE;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == 0 || pid == GetCurrentProcessId() || listing.seen.contains(pid)) {
        return TRUE;
    }
    Program program;
    program.pid = pid;
    program.window = QString::fromWCharArray(title);
    if (HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid)) {
        wchar_t path[1024] = {};
        DWORD size = 1023;
        if (QueryFullProcessImageNameW(process, 0, path, &size)) {
            program.path = QDir::fromNativeSeparators(QString::fromWCharArray(path, static_cast<int>(size)));
            program.name = QFileInfo(program.path).fileName();
        }
        BOOL wow = FALSE;
        program.is32 = IsWow64Process(process, &wow) && wow;
        CloseHandle(process);
    }
    if (program.name.isEmpty()) {
        return TRUE; // a program of the system's that may not be looked at
    }
    listing.seen.insert(pid, 1);
    listing.programs.append(program);
    return TRUE;
}

QList<Program> Real() {
    Listing listing;
    EnumWindows(EachWindow, reinterpret_cast<LPARAM>(&listing));
    return listing.programs;
}
#else
QList<Program> Real() {
    QList<Program> programs = ProgramsIn(QStringLiteral("/proc"), QCoreApplication::applicationPid());
    QList<WindowOf> windows;
    for (const X11::Window& window : X11::Windows()) {
        windows.append({window.title, window.program, window.pid});
    }
    GiveWindows(programs, windows);
    return programs;
}
#endif

/// The files a Windows program runs in under Wine and Proton, as /proc/PID/exe names them.
bool IsWineLoader(const QString& file) {
    return file == QStringLiteral("wine-preloader") || file == QStringLiteral("wine64-preloader") || file == QStringLiteral("wine") || file == QStringLiteral("wine64");
}

/// The file a process runs: its path, without what the system adds once the file was replaced.
QString RunsFile(const QString& process) {
    return QFileInfo(process + QStringLiteral("/exe")).symLinkTarget().remove(QStringLiteral(" (deleted)"));
}

QByteArray Whole(const QString& file) {
    QFile in(file);
    return in.open(QIODevice::ReadOnly) ? in.readAll() : QByteArray();
}

/// The Windows program of a process of Wine's, as Wine leaves it at the front of the process's
/// command line ("Z:\games\Kaitou\kaitou.exe", then its arguments). The short name the system
/// keeps (15 letters at most) where there is none.
QString WindowsPath(const QString& process) {
    const QByteArray line = Whole(process + QStringLiteral("/cmdline"));
    const QString first = QString::fromUtf8(line.left(line.indexOf('\0') < 0 ? line.size() : line.indexOf('\0'))).trimmed();
    return first.isEmpty() ? QString::fromUtf8(Whole(process + QStringLiteral("/comm"))).trimmed() : first;
}

QString WindowsName(const QString& path) {
    return path.mid(std::max(path.lastIndexOf(QLatin1Char('\\')), path.lastIndexOf(QLatin1Char('/'))) + 1);
}

/// Whether the file is a 32-bit program of Linux's (its ELF class).
bool Is32(const QString& file) {
    QFile in(file);
    const QByteArray head = in.open(QIODevice::ReadOnly) ? in.read(5) : QByteArray();
    return head.size() == 5 && head.startsWith("\x7f" "ELF") && head[4] == 1;
}

bool SameName(const QString& a, const QString& b) {
    return a.compare(b, Qt::CaseInsensitive) == 0;
}
} // namespace

QList<Program> ProgramsIn(const QString& folder, qint64 self) {
    QList<Program> programs;
    const QDir proc(folder);
    for (const QString& entry : proc.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        bool number = false;
        const qint64 pid = entry.toLongLong(&number);
        if (!number || pid == self) {
            continue;
        }
        const QFileInfo info(proc.filePath(entry));
#ifndef _WIN32
        if (info.ownerId() != getuid()) {
            continue;
        }
#endif
        const QString path = RunsFile(info.filePath());
        if (path.isEmpty()) {
            continue;
        }
        Program program;
        program.pid = pid;
        program.path = path;
        program.name = QFileInfo(path).fileName();
        if (IsWineLoader(program.name)) {
            // A Windows program: its own name and path, as a title remembers them from Windows.
            // 32-bit by the Wine it runs in, which is right for every Proton to 2026 (a Wine that
            // runs 32-bit programs in its 64-bit loader says 64 here).
            program.wine = true;
            program.is32 = Is32(path);
            program.path = WindowsPath(info.filePath());
            program.name = WindowsName(program.path);
        }
        programs.append(program);
    }
    // The newest first: a game just started is what is wanted.
    std::sort(programs.begin(), programs.end(), [](const Program& a, const Program& b) { return a.pid > b.pid; });
    return programs;
}

void GiveWindows(QList<Program>& programs, const QList<WindowOf>& windows, const QString& proc) {
    for (const WindowOf& window : windows) {
        Program* whose = nullptr;
        // Proton names every window of a game that Steam started "steam_app_<its app>", whatever
        // its program (a PC game Furoshiki started under Steam, as in Game Mode on the Deck).
        const QString steam_prefix = QStringLiteral("steam_app_");
        const quint32 steam_app = window.program.startsWith(steam_prefix) ? window.program.mid(steam_prefix.size()).toUInt() : 0;
        if (window.program.endsWith(QStringLiteral(".exe"), Qt::CaseInsensitive)) {
            for (Program& program : programs) {
                if (program.wine && SameName(program.name, window.program) && (whose == nullptr || program.pid == window.pid)) {
                    whose = &program;
                }
            }
        } else if (window.pid > 0) {
            for (Program& program : programs) {
                // A Wine program's by its number only where that process was started as the same
                // Steam app: inside Steam's container the number may be a stranger's.
                if (program.pid == window.pid && (!program.wine || (steam_app != 0 && SteamAppOf(program.pid, proc) == steam_app))) {
                    whose = &program;
                }
            }
        }
        if (whose != nullptr && whose->window.isEmpty()) {
            whose->window = window.title;
        }
    }
}

std::optional<WineProcess> WineOf(qint64 pid, const QString& proc) {
    const QString process = proc + QLatin1Char('/') + QString::number(pid);
    const QFileInfo runs(RunsFile(process));
    if (pid <= 0 || !IsWineLoader(runs.fileName())) {
        return std::nullopt;
    }
    WineProcess wine;
    wine.name = WindowsName(WindowsPath(process));
    QString named, compat;
    for (const QByteArray& one : Whole(process + QStringLiteral("/environ")).split('\0')) {
        if (one.isEmpty()) {
            continue;
        }
        const QString entry = QString::fromUtf8(one);
        wine.environment.append(entry);
        if (entry.startsWith(QStringLiteral("WINEPREFIX="))) {
            wine.prefix = entry.mid(11);
        } else if (entry.startsWith(QStringLiteral("STEAM_COMPAT_DATA_PATH="))) {
            compat = entry.mid(23);
        } else if (entry.startsWith(QStringLiteral("WINELOADER="))) {
            named = entry.mid(11);
        }
    }
    if (wine.prefix.isEmpty() && !compat.isEmpty()) {
        wine.prefix = compat + QStringLiteral("/pfx"); // Proton's, inside the game's compatibility folder
    }
    // The Wine to start the engine with, a 64-bit program. Since Wine 10 a process runs in
    // lib/wine/<arch>-unix and the launcher is bin/wine three folders up (seen with GE-Proton 11,
    // whose bin has "wine" alone); before, both were in bin, the 64-bit one as wine64.
    QStringList loaders;
    if (runs.path().endsWith(QStringLiteral("-unix"))) {
        const QString bin = QDir::cleanPath(runs.path() + QStringLiteral("/../../../bin"));
        loaders << bin + QStringLiteral("/wine64") << bin + QStringLiteral("/wine");
    }
    loaders << runs.path() + QStringLiteral("/wine64") << runs.path() + QStringLiteral("/wine") << named;
    for (const QString& file : loaders) {
        if (!file.isEmpty() && QFileInfo(file).isFile()) {
            wine.loader = file;
            break;
        }
    }
    if (wine.name.isEmpty() || wine.loader.isEmpty()) {
        return std::nullopt;
    }
    return wine;
}

quint32 SteamAppOf(qint64 pid, const QString& proc) {
    for (int level = 0; level < 64 && pid > 1; ++level) {
        const QString process = proc + QLatin1Char('/') + QString::number(pid);
        const QList<QByteArray> words = Whole(process + QStringLiteral("/cmdline")).split('\0');
        if (words.contains("SteamLaunch")) {
            for (const QByteArray& word : words) {
                if (word.startsWith("AppId=")) {
                    return word.mid(6).toUInt();
                }
            }
        }
        // The process above it: the fourth field of stat, after the name in brackets (which may
        // hold spaces and brackets of its own).
        const QByteArray stat = Whole(process + QStringLiteral("/stat"));
        const QList<QByteArray> after = stat.mid(stat.lastIndexOf(')') + 1).simplified().split(' ');
        pid = after.size() > 1 ? after[1].toLongLong() : 0;
    }
    return 0;
}

QList<Program> Programs() {
    const QString fake = qEnvironmentVariable("READER_HOME_FAKE_PROGRAMS");
    if (fake.isEmpty()) {
        return Real();
    }
    QList<Program> programs, real;
    bool asked = false;
    for (const QString& entry : fake.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QStringList parts = entry.split(QLatin1Char('|'));
        if (parts.size() < 2) {
            continue;
        }
        Program program;
        program.name = parts[1];
        program.window = parts.value(2);
        program.is32 = parts.value(3) == QStringLiteral("32");
        if (parts[0] == QStringLiteral("?")) {
            if (!asked) {
                real = Real();
                asked = true;
            }
            const auto found = std::find_if(real.begin(), real.end(), [&](const Program& one) { return SameName(one.name, program.name); });
            if (found == real.end()) {
                continue;
            }
            program.pid = found->pid;
            program.path = found->path;
        } else {
            program.pid = parts[0].toLongLong();
        }
        programs.append(program);
    }
    return programs;
}

void ProgramsAside(QObject* owner, std::function<void(const QList<Program>&)> done) {
    static QList<std::pair<QPointer<QObject>, std::function<void(const QList<Program>&)>>> asked;
    asked.append({owner, std::move(done)});
    if (asked.size() > 1) {
        return;
    }
    Aside(QCoreApplication::instance(), [] { return Programs(); }, [](const QList<Program>& programs) {
        const auto all = std::exchange(asked, {});
        for (const auto& [whose, then] : all) {
            if (whose) {
                then(programs);
            }
        }
    });
}

std::optional<Program> ProgramNamed(const QString& name) {
    return name.isEmpty() ? std::nullopt : ProgramNamed(name, Programs());
}

std::optional<Program> ProgramNamed(const QString& name, const QList<Program>& programs) {
    if (name.isEmpty()) {
        return std::nullopt;
    }
    // The newest of that name; of several, one that shows a window (the game, not its helper).
    std::optional<Program> found;
    for (const Program& program : programs) {
        if (SameName(program.name, name) && (!found || (found->window.isEmpty() && !program.window.isEmpty()))) {
            found = program;
        }
    }
    return found;
}

bool Runs(qint64 pid) {
    if (pid <= 0) {
        return false;
    }
#ifdef _WIN32
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(pid));
    if (process == nullptr) {
        return false;
    }
    const bool runs = WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
    CloseHandle(process);
    return runs;
#else
    return kill(static_cast<pid_t>(pid), 0) == 0;
#endif
}

Program ProgramOfWindow(const QList<Program>& programs, quintptr handle, const QString& title) {
#ifdef _WIN32
    if (handle != 0) {
        DWORD pid = 0;
        GetWindowThreadProcessId(reinterpret_cast<HWND>(handle), &pid);
        for (const Program& program : programs) {
            if (pid != 0 && program.pid == static_cast<qint64>(pid)) {
                return program;
            }
        }
    }
#else
    (void)handle;
#endif
    for (const Program& program : programs) {
        if (!title.isEmpty() && program.window == title) {
            return program;
        }
    }
    return {};
}

} // namespace Home::Hooks
