// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_runner.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include "hook_fetch.h"
#include "hook_scripts.h"

namespace Home::Hooks {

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
    said.clear();
    fault.clear();
    attached = false;
    stopping = false;
    QStringList command;
    QByteArray input;
    if (plan.engine == Engine::Agent) {
        const QString inject = FridaInject(plan.shared);
        if (inject.isEmpty()) {
            error = QStringLiteral("Hook scripts need frida-inject, which is missing from Furoshiki's hooks folder. Unzip Furoshiki again");
            return false;
        }
        QFile host(QStringLiteral(":/hooks/agent_host.js"));
        if (!host.open(QIODevice::ReadOnly)) {
            error = QStringLiteral("This build of Furoshiki can't run hook scripts. Use OCR for this game");
            return false;
        }
        storage = Agent::LoadStorage(plan.shared, plan.title, plan.pid);
#ifndef HOME_PUBLIC
        const QString bundle = Agent::IsModule(plan.script) ? Agent::ModuleBundle(plan.script, QString::fromUtf8(host.readAll()), error)
                                                            : Agent::Bundle(ScriptsFolder(plan.shared), plan.script, QString::fromUtf8(host.readAll()), storage, error);
#else
        const QString bundle = Agent::Bundle(ScriptsFolder(plan.shared), plan.script, QString::fromUtf8(host.readAll()), storage, error);
#endif
        if (bundle.isEmpty()) {
            return false;
        }
        const QString file = HooksFolder(plan.shared) + QStringLiteral("/run/%1.js").arg(plan.title.isEmpty() ? QStringLiteral("wizard") : plan.title);
        QDir().mkpath(QFileInfo(file).path());
        QSaveFile out(file);
        if (!out.open(QIODevice::WriteOnly) || out.write(bundle.toUtf8()) <= 0 || !out.commit()) {
            error = QStringLiteral("Couldn't save the hook script to %1. Check that the folder can be written").arg(file);
            return false;
        }
        // QuickJS, as Agent runs its scripts.
        command = {inject, QStringLiteral("-p"), QString::number(plan.pid), QStringLiteral("-s"), QDir::toNativeSeparators(file), QStringLiteral("-R"), QStringLiteral("qjs")};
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
    process.setWorkingDirectory(QFileInfo(command.first()).isAbsolute() ? QFileInfo(command.first()).path() : QString());
    process.start();
    if (!input.isEmpty()) {
        process.write(input);
    }
    emit Changed();
    return true;
}

void Runner::Stop() {
    keep.stop();
    rest.stop();
    if (process.state() == QProcess::NotRunning) {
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
        const QByteArray line = buffer.left(end);
        buffer.remove(0, end + 1);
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
