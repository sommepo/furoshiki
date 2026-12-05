// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_runner.h"

#include <algorithm>
#include <chrono>
#include <thread>
#include <utility>
#if defined(__linux__)
#include <csignal>
#include <sys/types.h>
#include <unistd.h>
#endif

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSaveFile>
#include <QStandardPaths>
#include "hook_fetch.h"
#include "hook_scripts.h"

namespace Home::Hooks {

namespace {
/// One word of a shell's command line, whatever is in it.
QString ShellWord(const QString& word) {
    return QLatin1Char('\'') + QString(word).replace(QLatin1Char('\''), QStringLiteral("'\\''")) + QLatin1Char('\'');
}
} // namespace

int EndMarkedHooks(qint64 game_pid, const QString& proc) {
#if defined(__linux__)
    if (game_pid <= 0) {
        return 0;
    }
    const QByteArray mark = "FUROSHIKI_GAME_PID=" + QByteArray::number(game_pid);
    QList<pid_t> marked;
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
        const QList<QByteArray> words = environ.readAll().split('\0');
        if (words.contains(mark)) {
            marked.append(static_cast<pid_t>(pid));
        }
    }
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
        // frida-inject.exe under Wine stops at its start without a terminal (it asks Windows for
        // the console's code page, is refused, and its warning about that ends it: seen on a
        // Deck, GE-Proton 11, 2026-12-03). script(1) gives it one. A terminal breaks a line at
        // its width, so it is made as wide as it may be; the host sends longer messages in
        // parts (hooks/agent_host.js).
        QStringList words;
        for (const QString& word : start.command) {
            words.append(ShellWord(word));
        }
        start.command = {terminal, QStringLiteral("-qec"), QStringLiteral("stty cols 32000 rows 50 2>/dev/null; exec ") + words.join(QLatin1Char(' ')), QStringLiteral("/dev/null")};
    }
    return start;
}

Runner::Runner(QObject* parent) : QObject(parent) {
    connect(&process, &QProcess::readyReadStandardOutput, this, [this] { Read(false); });
    connect(&process, &QProcess::readyReadStandardError, this, [this] { Read(true); });
    connect(&process, &QProcess::finished, this, [this](int code, QProcess::ExitStatus) {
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
        if (stopping) {
            return;
        }
        const QString why = !fault.isEmpty() ? fault : code != 0 && !said.isEmpty() ? said.last() : QStringLiteral("the game closed");
        fault = why;
        emit Changed();
        emit Ended(why);
    });
    connect(&process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart && !stopping) {
            fault = QStringLiteral("couldn't start %1").arg(QFileInfo(process.program()).fileName());
            emit Changed();
            emit Ended(fault);
        }
    });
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
    attached = false;
    stopping = false;
    QStringList command;
    QByteArray input;
    QString folder;
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    if (plan.engine == Engine::Agent) {
        // A Windows game on Linux (Wine, Proton) is met from inside its Wine, by Windows' engine.
        const std::optional<WineProcess> wine = WineOf(plan.pid);
        const QString inject = wine ? FridaInjectForWine(plan.shared) : FridaInject(plan.shared);
        const QString terminal = wine ? QStandardPaths::findExecutable(QStringLiteral("script")) : QString();
        if (wine && terminal.isEmpty()) {
            error = QStringLiteral("Couldn't attach to this Windows game because \"script\" (part of util-linux) is missing. Install util-linux, or use OCR for this game.");
            return false;
        }
        if (inject.isEmpty()) {
            error = wine ? QStringLiteral("This game runs under Wine or Proton, and hook scripts need Windows' frida-inject for it. Put frida-inject.exe in %1/frida-%2")
                               .arg(HooksFolder(plan.shared), FridaVersion)
                         : QStringLiteral("Hook scripts need frida-inject, which is missing from Furoshiki's hooks folder. Unzip Furoshiki again");
            return false;
        }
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
#ifndef HOME_PUBLIC
        const QString bundle = Agent::IsModule(plan.script) ? Agent::ModuleBundle(plan.script, host_text, error) : Agent::Bundle(ScriptsFolder(plan.shared), plan.script, host_text, storage, error);
#else
        const QString bundle = Agent::Bundle(ScriptsFolder(plan.shared), plan.script, host_text, storage, error);
#endif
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
            // A hook of this game left by a Furoshiki that was ended at once: never two modules.
            if (const int left = EndMarkedHooks(plan.pid)) {
                qInfo("hook: ended %d process(es) of a hook of this game left from before", left);
            }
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
        if (command.isEmpty()) {
            error = QStringLiteral("Textractor isn't downloaded yet. Add the game again to download it");
            return false;
        }
        input = TextractorCommands(plan.pid, plan.codes);
    } else {
        command = LunaCommand(plan.shared);
        if (command.isEmpty()) {
            error = QStringLiteral("LunaHook isn't downloaded yet. Add the game again to download it");
            return false;
        }
        command << QString::number(plan.pid) << (plan.is32 ? QStringLiteral("32") : QStringLiteral("64"));
        for (const QString& code : plan.codes) {
            if (LooksLikeHookCode(code)) {
                command << code.trimmed();
            }
        }
    }
    process.setProgram(command.first());
    process.setArguments(command.mid(1));
    process.setWorkingDirectory(!folder.isEmpty() ? folder : QFileInfo(command.first()).isAbsolute() ? QFileInfo(command.first()).path() : QString());
    process.setProcessEnvironment(environment);
    process.start();
    if (!input.isEmpty()) {
        process.write(input);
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
    const qint64 under_wine = std::exchange(wine_game, 0);
    if (process.state() == QProcess::NotRunning) {
        EndMarkedHooks(under_wine);
        return;
    }
    stopping = true;
    if (plan.engine == Engine::Textractor) {
        const QString detach = QStringLiteral("detach -P%1\n").arg(plan.pid);
        process.write(QByteArray(reinterpret_cast<const char*>(detach.utf16()), detach.size() * 2));
        process.waitForBytesWritten(200);
    }
    process.closeWriteChannel();
    // frida-inject takes its script out of the game when it is asked to end; a console program
    // on Windows cannot be asked, and Frida lets go of the game by itself when its host is gone.
    process.terminate();
    if (!process.waitForFinished(1500)) {
        process.kill();
        process.waitForFinished(1500);
    }
    // Under Wine the child is script(1); start.exe and frida-inject.exe are Wine's processes.
    EndMarkedHooks(under_wine);
    attached = false;
    emit Changed();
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
    const QByteArray bytes = errors ? process.readAllStandardError() : process.readAllStandardOutput();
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
            emit Line(thread, text);
        }
        break;
    }
    case Event::Said:
        Say(event.text);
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
    case Event::Placed:
        attached = true;
        threads.Note(event);
        emit Placed(event);
        break;
    case Event::Cleared:
        emit Cleared();
        return;
    }
    emit Changed();
}

} // namespace Home::Hooks
