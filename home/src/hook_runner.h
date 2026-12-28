// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// One hook engine against one process: the engine as a child process of
// Furoshiki (frida-inject with an Agent script's bundle, Textractor's CLI, Furoshiki's LunaHook
// host), its output read into threads and their lines (hook_engine.h). The wizard runs one to
// show the threads; a title read by a hook runs one for as long as its game does.

#include <memory>
#include <QFile>
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>
#include "hook_engine.h"
#include "hook_processes.h"

namespace Home::Hooks {

struct Plan {
    Engine engine{Engine::Agent};
    qint64 pid{};
    bool is32{};
    QString script;    ///< Agent: the script's file among the fetched scripts
    QStringList codes; ///< LunaHook, Textractor: hook codes put in besides the engine's own
    QString title;     ///< Whose storage an Agent script's is ("wizard" before it has a name)
    QString shared;    ///< The shared folder
};

/// How frida-inject is started against a Windows game that Wine or Proton runs (Linux, the Steam
/// Deck): Windows' frida-inject.exe by the game's own
/// Wine, in the game's prefix and environment, so that a script meets the game as it does on
/// Windows. The game is named, not numbered: a process's number in Wine is not Linux's. `wrapper`
/// (READER_HOME_WINE_INJECT) is a program put in front of the whole command, for a Wine that must
/// be entered some other way (a container); it finds Linux's number of the game in
/// FUROSHIKI_GAME_PID. `terminal` is script(1)'s path: the whole command is then run by it with a
/// terminal, which frida-inject.exe needs under Wine; without one the command is as it is.
struct WineStart {
    QStringList command;
    QStringList environment; ///< "NAME=value" each: the game's, without what is its own only
};
[[nodiscard]] WineStart InjectUnderWine(const WineProcess& wine, qint64 pid, const QString& inject, const QString& script, const QString& wrapper, const QString& terminal = {});
/// Terminates every process carrying FUROSHIKI_GAME_PID=`game_pid` in its environment (`proc`
/// defaults to /proc and is overridable in tests). Under Wine, script(1), start.exe, and
/// frida-inject.exe are not all direct children of Furoshiki, so killing only the child process
/// can leave orphaned injectors attached to the game and cause duplicate injection on restart.
/// Sends SIGTERM, then SIGKILL after one second to any survivors. Returns the number of matching
/// processes found, or 0 if /proc is unavailable.
int EndMarkedHooks(qint64 game_pid, const QString& proc = QStringLiteral("/proc"));
/// Waits for every engine that a Runner stopped to be gone (three seconds each at most). For the
/// end of the program: nothing waits for them before that.
void FinishStopped();
/// How many engines that were stopped still have a process.
[[nodiscard]] int StillStopping();

/// How long to leave a game alone that its hook could not get into `failures` times in a row: 1.5
/// seconds, doubled each time, up to a minute.
[[nodiscard]] constexpr qint64 HookAgainAfterMs(int failures) {
    qint64 wait = 1500;
    for (int i = 1; i < failures && wait < 60000; ++i) {
        wait *= 2;
    }
    return wait < 60000 ? wait : 60000;
}

class Runner : public QObject {
    Q_OBJECT

public:
    explicit Runner(QObject* parent = nullptr);
    ~Runner() override;

    /// Starts the engine. False, with `error`, when it cannot be (no engine here, no script).
    /// While an engine stopped before is still letting go of the same process, the start waits for
    /// it (two copies of a script would answer each other): Running() is true meanwhile, and a
    /// start that then fails says so through Ended().
    bool Start(const Plan& plan, QString& error);
    /// Lets go of the game. Returns at once: the engine's process ends by itself, is killed after
    /// 1.5 seconds, and nothing more is heard of it.
    void Stop();
    [[nodiscard]] bool Running() const {
        return queued || (process && process->state() != QProcess::NotRunning);
    }
    /// The engine reached the process (Agent: the script loaded).
    [[nodiscard]] bool Attached() const {
        return attached;
    }
    /// Whether an Agent script that loaded has also found what it hooks in this game. One written
    /// for another game, or another version of it, loads without an error and hooks nothing.
    [[nodiscard]] bool FoundItsText() const {
        return attached && fault.isEmpty() && (heard || (hooks > 0 && (missing == 0 || named > 0)));
    }
    [[nodiscard]] const Plan& Current() const {
        return plan;
    }
    [[nodiscard]] const QList<Thread>& Threads() const {
        return threads.All();
    }
    /// What the engine and the script said last, the newest last (a few lines).
    [[nodiscard]] const QStringList& Said() const {
        return said;
    }
    /// The last fault, if any: a script's error, an engine's refusal, why it ended.
    [[nodiscard]] const QString& Fault() const {
        return fault;
    }
    /// Concise status string for logs and tests (e.g. "hooked · 3 threads", "hooking", "ended: …").
    [[nodiscard]] QString Status() const;
    /// Display status sentence for the UI (e.g. "Connected · 3 texts", "Connecting to the game…", "Stopped: …").
    [[nodiscard]] QString Sentence() const;
    /// Whether Furoshiki has the controller now (its popup over the game does): the game is
    /// then told its controller is at rest (hooks/agent_host.js, keepPadFromGame). Said through
    /// one byte of a file in the hooks' run folder, '1' or '0', which the script maps.
    void SetPadHeld(bool held);

signals:
    void Line(const Home::Hooks::Thread& thread, const QString& text);
    void Changed();
    /// Emitted when the hook engine process exits (game closed or engine error), with a UI-ready reason.
    void Ended(const QString& why);

private:
    void Read(bool errors);
    void Take(const Event& event);
    void Say(const QString& text);
    /// A process of its own for the next engine, its output and its end read by this.
    void MakeProcess();
    /// Start, once nothing holds the game any more.
    bool Begin(QString& error);
    void BeginQueued();

    std::unique_ptr<QProcess> process; ///< Handed on by Stop, which does not wait for its end
    QTimer rest, keep;
    Plan plan;
    Hooks::Threads threads;
    TextractorReader textractor;
    QByteArray out_buffer, error_buffer;
    InjectLines joined; ///< The engine's output lines through a terminal (a game under Wine)
    QStringList said;
    QString fault;
    bool attached{};
    bool heard{}; ///< a text came
    int hooks{};   ///< an Agent script's hooks in the game now (hooks/agent_host.js counts them)
    int named{}, missing{}; ///< functions its library said it hooked, and did not find
    bool queued{}; ///< Start waits for the engine before it to be gone
    qint64 wine_game{}; ///< The game's pid while its hook runs under Wine (EndMarkedHooks)
    QJsonObject storage;
    bool storage_dirty{};
    QFile pad_file;           ///< SetPadHeld's, while an Agent script runs
    uchar* pad_byte{};        ///< Its byte, mapped
    bool pad_held{};
    /// Makes the file at `path` with '0' in it and maps it; false where it cannot be.
    bool OpenPadFile(const QString& path);
    void ClosePadFile();
};

} // namespace Home::Hooks
