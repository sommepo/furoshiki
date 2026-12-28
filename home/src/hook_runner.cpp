// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_runner.h"

#include <algorithm>
#include <chrono>
#include <functional>
#include <thread>
#include <utility>
#if defined(__linux__)
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSignalBlocker>
#include <QPointer>
#include <QStandardPaths>
#include "aside.h"
#include "hook_fetch.h"
#include "hook_scripts.h"

namespace Home::Hooks {

namespace {
/// One word of a shell's command line, whatever is in it.
QString ShellWord(const QString& word) {
    return QLatin1Char('\'') + QString(word).replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QLatin1Char('\'');
}
} // namespace

namespace {
#if defined(__linux__)
/// The processes that carry the game's mark.
QList<pid_t> MarkedHooks(qint64 game_pid, const QString& proc) {
    QList<pid_t> marked;
    if (game_pid <= 0) {
        return marked;
    }
    const QByteArray mark = "FUROSHIKI_GAME_PID=" + QByteArray::number(game_pid);
    const QStringList entries = QDir(proc).entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (const QString& entry : entries) {
        bool number = false;
        const qint64 pid = entry.toLongLong(&number);
        if (!number || pid <= 0 || pid == getpid()) {
            continue;
        }
        QFile environ(proc + QLatin1Char('/') + entry + QStringLiteral("/environ"));
        if (!environ.open(QIODevice::ReadOnly)) {
            continue; // another user's, or gone
        }
        if (environ.readAll().split('\0').contains(mark)) {
            marked.append(static_cast<pid_t>(pid));
        }
    }
    return marked;
}
#endif

/// The engines that were stopped, until their processes are gone. A process is asked to end,
/// killed when it has not after a while, and under Wine what it started is ended too. All of it
/// goes by the event loop; only Finish waits.
class Stopped : public QObject {
public:
    static Stopped& Instance() {
        static QPointer<Stopped> one;
        if (!one) {
            one = new Stopped;
            one->setParent(QCoreApplication::instance());
        }
        return *one;
    }

    /// `ask`: the process can be asked to end; else it is killed at once.
    void Take(std::unique_ptr<QProcess> process, qint64 game, bool ask, bool under_wine) {
        const int id = ++last;
        QProcess* const raw = process.release();
        raw->setParent(this);
        entries.append({id, raw, game, under_wine});
        connect(raw, &QProcess::finished, this, [this, id] { Ended(id); });
        if (raw->state() == QProcess::NotRunning) {
            Ended(id);
            return;
        }
        if (!ask) {
            raw->kill();
        } else if (raw->bytesToWrite() == 0) {
            raw->terminate();
        } else {
            // What was written last (Textractor's "detach") is given a moment to reach it.
            connect(raw, &QProcess::bytesWritten, raw, [raw] {
                if (raw->bytesToWrite() == 0) {
                    raw->terminate();
                }
            });
            QTimer::singleShot(WriteMs, raw, [raw] { raw->terminate(); });
        }
        QTimer::singleShot(EndMs, raw, [raw] { raw->kill(); });
        QTimer::singleShot(2 * EndMs, raw, [this, id] {
            qWarning("hook: an engine's process does not end; left behind");
            Ended(id);
        });
    }

    /// Ends what an earlier run of the program left hooked in the game.
    void Sweep(qint64 game) {
        const int id = ++last;
        entries.append({id, nullptr, game, true});
        Ended(id);
    }

    [[nodiscard]] bool Holds(qint64 game) const {
        return std::any_of(entries.begin(), entries.end(), [&](const Entry& one) { return one.game == game; });
    }
    [[nodiscard]] int Count() const {
        return static_cast<int>(entries.size());
    }
    /// Calls `then` once nothing holds the game, unless `owner` is gone by then.
    void Await(qint64 game, QObject* owner, std::function<void()> then) {
        waiting.append({game, owner, std::move(then)});
    }

    void Finish() {
        waiting.clear();
        const QList<Entry> left = std::exchange(entries, {});
        for (const Entry& one : left) {
            if (one.process != nullptr) {
                one.process->disconnect(this);
                if (one.process->state() != QProcess::NotRunning && !one.process->waitForFinished(EndMs)) {
                    one.process->kill();
                    one.process->waitForFinished(EndMs);
                }
            }
            if (one.under_wine) {
                EndMarkedHooks(one.game);
            }
            delete one.process;
        }
    }

private:
    static constexpr int WriteMs = 200, EndMs = 1500;
    struct Entry {
        int id{};
        QProcess* process{};
        qint64 game{};
        bool under_wine{};
    };
    struct Waiting {
        qint64 game{};
        QPointer<QObject> owner;
        std::function<void()> then;
    };

    void Ended(int id) {
        const auto one = std::find_if(entries.begin(), entries.end(), [&](const Entry& entry) { return entry.id == id; });
        if (one == entries.end()) {
            return;
        }
        if (QProcess* const process = std::exchange(one->process, nullptr)) {
            process->disconnect(this);
            if (process->state() == QProcess::NotRunning) {
                process->deleteLater();
            } else {
                process->setParent(nullptr); // deleting it would wait for its end
            }
        }
        if (one->under_wine) {
            // Under Wine the child is script(1); start.exe and frida-inject.exe are Wine's processes.
            one->under_wine = false;
            Aside(this, [game = one->game] { return EndMarkedHooks(game); }, [this, id](int found) {
                if (found > 0) {
                    qInfo("hook: ended %d process(es) of a hook", found);
                }
                Gone(id);
            });
            return;
        }
        Gone(id);
    }

    void Gone(int id) {
        entries.removeIf([&](const Entry& entry) { return entry.id == id; });
        QList<Waiting> due;
        for (auto it = waiting.begin(); it != waiting.end();) {
            if (Holds(it->game)) {
                ++it;
            } else {
                due.append(*it);
                it = waiting.erase(it);
            }
        }
        for (const Waiting& one : std::as_const(due)) {
            if (one.owner) {
                one.then();
            }
        }
    }

    QList<Entry> entries;
    QList<Waiting> waiting;
    int last{};
};
} // namespace

int EndMarkedHooks(qint64 game_pid, const QString& proc) {
#if defined(__linux__)
    QList<pid_t> marked = MarkedHooks(game_pid, proc);
    const int found = static_cast<int>(marked.size());
    for (const pid_t pid : std::as_const(marked)) {
        ::kill(pid, SIGTERM);
    }
    for (int wait = 0; wait < 20 && !marked.isEmpty(); ++wait) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        marked.removeIf([](pid_t pid) { return ::kill(pid, 0) != 0; });
    }
    for (const pid_t pid : std::as_const(marked)) {
        ::kill(pid, SIGKILL);
    }
    return found;
#else
    Q_UNUSED(game_pid);
    Q_UNUSED(proc);
    return 0;
#endif
}

void FinishStopped() {
    Stopped::Instance().Finish();
}

int StillStopping() {
    return Stopped::Instance().Count();
}

WineStart InjectUnderWine(const WineProcess& wine, qint64 pid, const QString& inject, const QString& script, const QString& wrapper, const QString& terminal) {
    WineStart start;
    bool prefix = false;
    // Not the game's preloaded libraries (Steam's overlay: every program started with them
    // complains on its error output); Wine's own chatter is turned off below; and not what Wine
    // set for the game's process alone (its connection to the Wine server is a file number that
    // only that process has: a program started with it never reaches the server).
    static const QStringList own{QStringLiteral("LD_PRELOAD="),      QStringLiteral("WINEDEBUG="),        QStringLiteral("FUROSHIKI_GAME_PID="),
                                 QStringLiteral("WINESERVERSOCKET="), QStringLiteral("WINELOADERNOEXEC="), QStringLiteral("WINEPRELOADRESERVE=")};
    for (const QString& entry : wine.environment) {
        if (std::any_of(own.begin(), own.end(), [&](const QString& name) { return entry.startsWith(name); })) {
            continue;
        }
        prefix = prefix || entry.startsWith(QStringLiteral("WINEPREFIX="));
        start.environment.append(entry);
    }
    if (!prefix && !wine.prefix.isEmpty()) {
        start.environment.append(QStringLiteral("WINEPREFIX=") + wine.prefix);
    }
    start.environment.append(QStringLiteral("WINEDEBUG=-all"));
    start.environment.append(QStringLiteral("FUROSHIKI_GAME_PID=%1").arg(pid));
    // The script by the name Wine has for a file of Linux's: every prefix has all of Linux as Z:.
    const QString file = QStringLiteral("Z:") + QString(script).replace(QLatin1Char('/'), QLatin1Char('\\'));
    start.command = {wine.loader, inject, QStringLiteral("-n"), wine.name, QStringLiteral("-s"), file, QStringLiteral("-R"), QStringLiteral("qjs")};
    if (!wrapper.isEmpty()) {
        start.command.prepend(wrapper);
    }
    if (!terminal.isEmpty()) {
        // Under Wine/GE-Proton, frida-inject.exe exits at startup without a PTY because its
        // console code page query fails. Wrapping it with script(1) provides a PTY; set a wide
        // column width to avoid line wrapping, and split longer messages in hooks/agent_host.js.
        QStringList words;
        for (const QString& word : start.command) {
            words.append(ShellWord(word));
        }
        start.command = {terminal, QStringLiteral("-qec"), QStringLiteral("stty cols 32000 rows 50 2>/dev/null; exec ") + words.join(QLatin1Char(' ')), QStringLiteral("/dev/null")};
    }
    return start;
}

void Runner::MakeProcess() {
    process = std::make_unique<QProcess>();
    connect(process.get(), &QProcess::readyReadStandardOutput, this, [this] { Read(false); });
    connect(process.get(), &QProcess::readyReadStandardError, this, [this] { Read(true); });
    connect(process.get(), &QProcess::finished, this, [this](int code, QProcess::ExitStatus status) {
        Read(false);
        Read(true);
        if (const auto event = textractor.Rest()) {
            Take(*event);
        }
        if (storage_dirty) {
            Agent::SaveStorage(plan.shared, plan.title, plan.pid, storage);
            storage_dirty = false;
        }
        attached = false;
        // A program that Windows ended for a fault has an exception's number for its exit code.
        const bool crashed = status == QProcess::CrashExit || static_cast<quint32>(code) >= 0xC0000000U;
        if (crashed) {
            qWarning("hook: %s crashed (code %08X)", qPrintable(QFileInfo(process->program()).fileName()), static_cast<quint32>(code));
        }
        const QString why = !fault.isEmpty()                 ? fault
                            : crashed                        ? QStringLiteral("%1 crashed").arg(NameOf(plan.engine))
                            : code != 0 && !said.isEmpty()   ? said.last()
                                                             : QStringLiteral("the game closed");
        fault = why;
        emit Changed();
        emit Ended(why);
    });
    connect(process.get(), &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) {
            const QString program = QFileInfo(process->program()).fileName();
#ifdef _WIN32
            fault = QStringLiteral("Windows didn't let %1 start. Check your antivirus").arg(program);
#else
            fault = QStringLiteral("couldn't start %1").arg(program);
#endif
            emit Changed();
            emit Ended(fault);
        }
    });
}

Runner::Runner(QObject* parent) : QObject(parent) {
    // A sentence of Textractor's is whole once nothing more of it came for a moment.
    rest.setSingleShot(true);
    rest.setInterval(80);
    connect(&rest, &QTimer::timeout, this, [this] {
        if (const auto event = textractor.Rest()) {
            Take(*event);
        }
    });
    keep.setInterval(5000);
    connect(&keep, &QTimer::timeout, this, [this] {
        if (storage_dirty) {
            Agent::SaveStorage(plan.shared, plan.title, plan.pid, storage);
            storage_dirty = false;
        }
    });
}

Runner::~Runner() {
    Stop();
}

namespace {

/// What keeps a plan's engine from being started at all, for the user; empty with nothing in the way.
QString Missing(const Plan& plan) {
    if (plan.engine == Engine::Textractor) {
        return TextractorCommand(plan.shared, plan.is32).isEmpty() ? QStringLiteral("Textractor isn't downloaded yet. Add the game again to download it") : QString();
    }
    if (plan.engine == Engine::Luna) {
        return LunaCommand(plan.shared).isEmpty() ? QStringLiteral("LunaHook isn't downloaded yet. Add the game again to download it") : QString();
    }
    if (const QString removed = Agent::RemovedModule(plan.script); !removed.isEmpty()) {
        return removed;
    }
    if (!WineOf(plan.pid)) {
        return FridaInject(plan.shared).isEmpty() ? QStringLiteral("Couldn't attach to this game: a required hook tool (frida-inject) is missing. Extract Furoshiki again, or use OCR instead") : QString();
    }
    if (QStandardPaths::findExecutable(QStringLiteral("script")).isEmpty()) {
        return QStringLiteral("Couldn't attach to this Windows game because \"script\" (part of util-linux) is missing. Install util-linux, or use OCR for this game.");
    }
    return FridaInjectForWine(plan.shared).isEmpty() ? QStringLiteral("Couldn't attach to this Windows game under Wine or Proton: Windows' frida-inject.exe is missing from %1/frida-%2. Put it there, or use OCR instead")
                                                           .arg(HooksFolder(plan.shared), FridaVersion)
                                                     : QString();
}

} // namespace

bool Runner::Start(const Plan& plan_, QString& error) {
    Stop();
    plan = plan_;
    threads.Clear();
    textractor.Reset();
    out_buffer.clear();
    error_buffer.clear();
    joined.Clear();
    said.clear();
    fault.clear();
    heard = false;
    hooks = named = missing = 0;
    attached = false;
    if (error = Missing(plan); !error.isEmpty()) {
        return false;
    }
    bool held = Stopped::Instance().Holds(plan.pid);
#if defined(__linux__)
    if (!held && plan.engine == Engine::Agent && WineOf(plan.pid) && !MarkedHooks(plan.pid, QStringLiteral("/proc")).isEmpty()) {
        // A hook of this game left by a Furoshiki that was ended at once: never two copies of a script.
        qInfo("hook: a hook of this game is left from before; it is ended first");
        Stopped::Instance().Sweep(plan.pid);
        held = true;
    }
#endif
    if (held) {
        queued = true;
        Stopped::Instance().Await(plan.pid, this, [this] { BeginQueued(); });
        emit Changed();
        return true;
    }
    return Begin(error);
}

void Runner::BeginQueued() {
    if (!queued) {
        return; // stopped while it waited
    }
    if (Stopped::Instance().Holds(plan.pid)) {
        Stopped::Instance().Await(plan.pid, this, [this] { BeginQueued(); });
        return;
    }
    queued = false;
    QString error;
    if (!Begin(error)) {
        fault = error;
        emit Changed();
        emit Ended(error);
    }
}

bool Runner::Begin(QString& error) {
    if (error = Missing(plan); !error.isEmpty()) {
        return false; // It may have gone while the start waited
    }
    QStringList command;
    QByteArray input;
    QString folder;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    if (plan.engine == Engine::Agent) {
        // A Windows game on Linux (Wine, Proton) is met from inside its Wine, by Windows' engine.
        const std::optional<WineProcess> wine = WineOf(plan.pid);
        const QString inject = wine ? FridaInjectForWine(plan.shared) : FridaInject(plan.shared);
        const QString terminal = wine ? QStandardPaths::findExecutable(QStringLiteral("script")) : QString();
        QFile host(QStringLiteral(":/hooks/agent_host.js"));
        if (!host.open(QIODevice::ReadOnly)) {
            error = QStringLiteral("This build of Furoshiki can't run hook scripts. Use OCR for this game");
            return false;
        }
        storage = Agent::LoadStorage(plan.shared, plan.title, plan.pid);
        // Under Wine the engine's output comes through a terminal: the host then writes ASCII
        // alone and long messages in parts (READER_HOME_HOOK_ASCII: the same anywhere, for a test).
        QString host_text = (wine || qEnvironmentVariableIntValue("READER_HOME_HOOK_ASCII") != 0 ? QStringLiteral("const FUROSHIKI_ASCII = true;\n") : QString());
        // The file that says whether Furoshiki has the controller (SetPadHeld), by the name the
        // game's side has for it: under Wine, Z: and the Linux path.
        const QString pad_path = HooksFolder(plan.shared) + QStringLiteral("/run/pad-%1").arg(plan.pid);
        if (OpenPadFile(pad_path)) {
            const QString in_game = wine ? QStringLiteral("Z:") + QString(pad_path).replace(QLatin1Char('/'), QLatin1Char('\\')) : QDir::toNativeSeparators(pad_path);
            const QString quoted = QString::fromUtf8(QJsonDocument(QJsonArray{in_game}).toJson(QJsonDocument::Compact));
            host_text += QStringLiteral("const FUROSHIKI_PAD_FILE = %1[0];\n").arg(quoted);
        }
        host_text += QString::fromUtf8(host.readAll());
        const QString bundle = Agent::Bundle(ScriptsFolder(plan.shared), plan.script, host_text, storage, error);
        if (bundle.isEmpty()) {
            return false;
        }
        // Under Wine the file is named to the engine on a Windows command line, where a name
        // in Japanese depends on the prefix's locale: a plain one there.
        const QString file = HooksFolder(plan.shared) +
                             (wine ? QStringLiteral("/run/wine-%1.js").arg(plan.pid) : QStringLiteral("/run/%1.js").arg(plan.title.isEmpty() ? QStringLiteral("wizard") : plan.title));
        QDir().mkpath(QFileInfo(file).path());
        QSaveFile out(file);
        if (!out.open(QIODevice::WriteOnly) || out.write(bundle.toUtf8()) <= 0 || !out.commit()) {
            error = QStringLiteral("Couldn't save the hook script to %1. Check that the folder can be written").arg(file);
            return false;
        }
        // QuickJS, as Agent runs its scripts.
        if (wine) {
            wine_game = plan.pid;
            const WineStart start = InjectUnderWine(*wine, plan.pid, inject, file, qEnvironmentVariable("READER_HOME_WINE_INJECT"), terminal);
            command = start.command;
            environment.clear();
            for (const QString& entry : start.environment) {
                environment.insert(entry.section(QLatin1Char('='), 0, 0), entry.section(QLatin1Char('='), 1));
            }
            folder = QFileInfo(inject).path();
            qInfo("hook: %s runs under Wine (%s), prefix %s", qUtf8Printable(wine->name), qUtf8Printable(QFileInfo(wine->loader).fileName()), wine->prefix.isEmpty() ? "not named" : "named");
        } else {
            command = {inject, QStringLiteral("-p"), QString::number(plan.pid), QStringLiteral("-s"), QDir::toNativeSeparators(file), QStringLiteral("-R"), QStringLiteral("qjs")};
        }
        keep.start();
    } else if (plan.engine == Engine::Textractor) {
        command = TextractorCommand(plan.shared, plan.is32);
        input = TextractorCommands(plan.pid, plan.codes);
    } else {
        command = LunaCommand(plan.shared);
        command << QString::number(plan.pid) << (plan.is32 ? QStringLiteral("32") : QStringLiteral("64"));
        for (const QString& code : plan.codes) {
            if (LooksLikeHookCode(code)) {
                command << code.trimmed();
            }
        }
    }
    MakeProcess();
    process->setProgram(command.first());
    process->setArguments(command.mid(1));
    process->setWorkingDirectory(!folder.isEmpty() ? folder : QFileInfo(command.first()).isAbsolute() ? QFileInfo(command.first()).path() : QString());
    process->setProcessEnvironment(environment);
    process->start();
    if (!input.isEmpty()) {
        process->write(input);
    }
    emit Changed();
    return true;
}

bool Runner::OpenPadFile(const QString& path) {
    ClosePadFile();
    QDir().mkpath(QFileInfo(path).path());
    pad_file.setFileName(path);
    // Not truncated: a game from before may still have it mapped, which Windows refuses to cut.
    if (!pad_file.open(QIODevice::ReadWrite) || !pad_file.seek(0) || pad_file.write("0", 1) != 1 || !pad_file.flush()) {
        qWarning("hook: the controller's file %s cannot be written: the game hears the controller with the popup open", qUtf8Printable(path));
        pad_file.close();
        return false;
    }
    pad_byte = pad_file.map(0, 1);
    if (pad_byte == nullptr) {
        qWarning("hook: the controller's file %s cannot be mapped: the game hears the controller with the popup open", qUtf8Printable(path));
        pad_file.close();
        return false;
    }
    pad_held = false;
    return true;
}

void Runner::ClosePadFile() {
    if (pad_byte != nullptr) {
        *pad_byte = '0';
        pad_file.unmap(pad_byte);
        pad_byte = nullptr;
    }
    if (pad_file.isOpen()) {
        pad_file.close();
        pad_file.remove(); // a game still mapping it keeps it on Windows: written again next time
    }
    pad_held = false;
}

void Runner::SetPadHeld(bool held) {
    if (pad_byte == nullptr || held == pad_held) {
        return;
    }
    pad_held = held;
    *pad_byte = held ? '1' : '0';
}

void Runner::Stop() {
    ClosePadFile();
    keep.stop();
    rest.stop();
    const bool under_wine = std::exchange(wine_game, 0) != 0;
    if (std::exchange(queued, false)) {
        emit Changed();
        return;
    }
    if (!process) {
        return;
    }
    // Nothing more is heard of it: what it said until now is read first, for its storage's sake.
    const bool ran = process->state() != QProcess::NotRunning;
    process->disconnect(this);
    if (ran) {
        const QSignalBlocker quiet(this);
        Read(false);
        Read(true);
    }
    if (storage_dirty) {
        Agent::SaveStorage(plan.shared, plan.title, plan.pid, storage);
        storage_dirty = false;
    }
    if (ran && plan.engine == Engine::Textractor) {
        const QString detach = QStringLiteral("detach -P%1\n").arg(plan.pid);
        process->write(QByteArray(reinterpret_cast<const char*>(detach.utf16()), detach.size() * 2));
    }
    if (ran) {
        process->closeWriteChannel();
    }
    // frida-inject takes its script out of the game when it is asked to end; a console program
    // on Windows cannot be asked, and Frida lets go of the game by itself when its host is gone.
#ifdef _WIN32
    const bool ask = plan.engine != Engine::Agent;
#else
    const bool ask = true;
#endif
    if (ran || under_wine) {
        Stopped::Instance().Take(std::move(process), plan.pid, ask, under_wine);
    }
    if (process) {
        process.release()->deleteLater(); // it may be one of its own signals that led here
    }
    attached = false;
    if (ran) {
        emit Changed();
    }
}

QString Runner::Status() const {
    if (!Running()) {
        return fault.isEmpty() ? QStringLiteral("not hooked") : QStringLiteral("ended · ") + fault;
    }
    if (!attached) {
        return QStringLiteral("hooking");
    }
    if (plan.engine == Engine::Agent) {
        return QStringLiteral("hooked");
    }
    const int count = static_cast<int>(threads.All().size());
    return QStringLiteral("hooked · %1 %2").arg(count).arg(count == 1 ? QStringLiteral("thread") : QStringLiteral("threads"));
}

QString Runner::Sentence() const {
    if (!Running()) {
        return fault.isEmpty() ? QStringLiteral("Not connected") : QStringLiteral("Stopped: ") + fault;
    }
    if (!attached) {
        return QStringLiteral("Connecting to the game…");
    }
    if (plan.engine == Engine::Agent) {
        return QStringLiteral("Connected");
    }
    const int count = static_cast<int>(threads.All().size());
    return QStringLiteral("Connected · %1 %2").arg(count).arg(count == 1 ? QStringLiteral("text") : QStringLiteral("texts"));
}

void Runner::Read(bool errors) {
    const QByteArray bytes = errors ? process->readAllStandardError() : process->readAllStandardOutput();
    if (bytes.isEmpty()) {
        return;
    }
    if (plan.engine == Engine::Textractor && !errors) {
        for (const Event& event : textractor.Take(bytes)) {
            Take(event);
        }
        rest.start();
        return;
    }
    QByteArray& buffer = errors ? error_buffer : out_buffer;
    buffer += bytes;
    qsizetype end;
    while ((end = buffer.indexOf('\n')) >= 0) {
        QByteArray line = buffer.left(end);
        buffer.remove(0, end + 1);
        if (plan.engine == Engine::Agent && !errors) {
            const std::optional<QByteArray> whole = joined.Take(line);
            if (!whole) {
                continue;
            }
            line = *whole;
        }
        std::optional<Event> event = plan.engine == Engine::Luna && !errors ? ReadLunaLine(line) : ReadInjectLine(line);
        if (plan.engine != Engine::Agent && errors && event) {
            event->kind = Event::Said;
        }
        if (event) {
            Take(*event);
        }
    }
}

void Runner::Say(const QString& text) {
    // Into the log as well: what a hook says is what a Share log needs when a game misbehaves.
    qInfo("hook said: %s", qUtf8Printable(text.left(300)));
    said.append(text);
    while (said.size() > 12) {
        said.removeFirst();
    }
}

void Runner::Take(const Event& event) {
    switch (event.kind) {
    case Event::Text: {
        attached = true;
        const QString text = CleanText(event.text);
        const Thread thread = threads.Note(event);
        if (!text.isEmpty()) {
            heard = true;
            emit Line(thread, text);
        }
        break;
    }
    case Event::Said:
        Say(event.text);
        if (plan.engine == Engine::Agent) {
            if (const QString counted = QStringLiteral("[furoshiki] hooks: "); event.text.startsWith(counted)) {
                hooks = QStringView(event.text).mid(counted.size()).trimmed().toInt();
            } else if (event.text.startsWith(QStringLiteral("Hook not found!"))) {
                ++missing;
            } else if (event.text.startsWith(QStringLiteral("Attach: "))) {
                ++named;
            }
        }
        // Agent's runtime says so once the script has run to its end.
        if (plan.engine == Engine::Agent && event.text.startsWith(QStringLiteral("[+] Agent loaded"))) {
            attached = true;
        }
        if (plan.engine == Engine::Agent && (event.text.startsWith(QStringLiteral("Failed to ")) || event.text.startsWith(QStringLiteral("Unable to ")))) {
            fault = event.text; // frida-inject's own refusal (no such process, not allowed to look into it)
        }
        break;
    case Event::Fault:
        fault = event.text;
        Say(event.text);
        break;
    case Event::Attached:
        attached = true;
        Say(plan.engine == Engine::Textractor ? event.text : QStringLiteral("attached"));
        break;
    case Event::Gone:
        Say(event.text);
        break;
    case Event::Storage:
        Agent::ApplyStorage(storage, event.which, event.op, event.args);
        storage_dirty = true;
        return;
    }
    emit Changed();
}

} // namespace Home::Hooks
