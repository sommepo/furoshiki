// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_try.h"

#include <algorithm>
#include <QtGlobal>

namespace Home {

HookTry::HookTry(QObject* parent) : QObject(parent) {
    step.setInterval(1000);
    connect(&step, &QTimer::timeout, this, &HookTry::Step);
    // A hook may say a line a moment after OCR has read it.
    settle.setSingleShot(true);
    settle.setInterval(700);
    connect(&settle, &QTimer::timeout, this, &HookTry::Judge);
    connect(&runner, &Hooks::Runner::Line, this, [this](const Hooks::Thread& thread, const QString& text) {
        if (on) {
            judge.Hook(thread.key, text);
        }
    });
}

QList<Hooks::Engine> HookTry::EnginesFor(const QString& shared, const QStringList& tried) {
    QList<Hooks::Engine> out;
    if (!Hooks::LunaCommand(shared).isEmpty() || Hooks::CanFetch(QStringLiteral("luna"))) {
        out.append(Hooks::Engine::Luna);
    }
    if (!Hooks::TextractorCommand(shared, false).isEmpty()) {
        out.append(Hooks::Engine::Textractor);
    }
    out.removeIf([&](Hooks::Engine engine) { return tried.contains(Hooks::KeyOf(engine)); });
    return out;
}

bool HookTry::CanTry(const Lines::Title& title) {
    return !title.process.isEmpty() && !AddCheck::NoGame(title.process) && Lines::EmulatorConsole(title.process, false).isEmpty() &&
           Lines::EmulatorConsole(title.window, true).isEmpty();
}

void HookTry::Start(const Lines::Title& title_, const QString& shared_) {
    Stop();
    title = title_;
    shared = shared_;
    if (!CanTry(title)) {
        return;
    }
    engines = EnginesFor(shared, title.tried);
    on = true;
    if (engines.isEmpty()) {
        // Said after this returns, as every other answer is.
        QTimer::singleShot(0, this, [this] {
            if (on && engines.isEmpty()) {
                Next("no engine is left");
            }
        });
        return;
    }
    step.start();
    Step();
}

void HookTry::Stop() {
    on = false;
    pid = 0;
    step.stop();
    settle.stop();
    runner.Stop();
    fetch.reset();
    judge = {};
}

void HookTry::Step() {
    if (!on || engines.isEmpty()) {
        return;
    }
    if (pid != 0) {
        const bool lost = !runner.Running() || !runner.Fault().isEmpty();
        if (!lost && (runner.Attached() || began.elapsed() < AttachMs)) {
            return;
        }
        if (!Hooks::Runs(pid)) {
            // The game was closed, which says nothing about the engine: tried again with the next start.
            runner.Stop();
            judge = {};
            pid = 0;
            return;
        }
        Next(lost ? qPrintable(runner.Fault()) : "it did not get into the game");
        return;
    }
    if (engines.first() == Hooks::Engine::Luna && Hooks::LunaCommand(shared).isEmpty()) {
        Fetch();
        return;
    }
    if (looking) {
        return;
    }
    looking = true;
    Hooks::ProgramsAside(this, [this](const QList<Hooks::Program>& programs) {
        looking = false;
        if (!on || pid != 0 || engines.isEmpty()) {
            return;
        }
        if (const auto program = Hooks::ProgramNamed(title.process, programs)) {
            Begin(*program);
        }
    });
}

void HookTry::Fetch() {
    if (fetch) {
        return;
    }
    fetch = Hooks::Fetch::TakeUp(); // begun while the game was added
    const bool begun = fetch && fetch->Key() == QStringLiteral("luna");
    if (!begun) {
        fetch = std::make_unique<Hooks::Fetch>();
    }
    connect(fetch.get(), &Hooks::Fetch::Done, this, [this](const QString&, bool ok, const QString& said) {
        qInfo("hook try: %s", qPrintable(said));
        // Out of the signal of the object that goes.
        QTimer::singleShot(0, this, [this, ok] {
            fetch.reset();
            if (!on) {
                return;
            }
            if (ok) {
                Step();
                return;
            }
            // Not marked as tried: the download is asked for again another day.
            engines.removeOne(Hooks::Engine::Luna);
            if (engines.isEmpty()) {
                Next("it could not be downloaded");
            }
        });
    });
    if (!begun && !fetch->Start(QStringLiteral("luna"), shared)) {
        fetch.reset();
        Next("it could not be downloaded");
    }
}

void HookTry::Begin(const Hooks::Program& program) {
    Hooks::Plan plan;
    plan.engine = engines.first();
    plan.pid = program.pid;
    plan.is32 = program.is32;
    plan.title = QStringLiteral("try");
    plan.shared = shared;
    pid = program.pid;
    judge = {};
    began.start();
    QString error;
    if (!runner.Start(plan, error)) {
        Next(qPrintable(error));
        return;
    }
    qInfo("hook try: %s with %s", qPrintable(Hooks::NameOf(plan.engine)), qPrintable(title.process));
}

void HookTry::Next(const char* why) {
    const QString reason = QString::fromUtf8(why); // it may point into what Stop clears
    runner.Stop();
    settle.stop();
    judge = {};
    pid = 0;
    if (!engines.isEmpty()) {
        const Hooks::Engine done = engines.takeFirst();
        qInfo("hook try: %s did not read %s: %s", qPrintable(Hooks::NameOf(done)), qPrintable(title.process), qPrintable(reason));
        title.tried.append(Hooks::KeyOf(done));
    }
    if (engines.isEmpty()) {
        title.hooks = QStringLiteral("none");
        on = false;
        step.stop();
    }
    emit Learned();
}

void HookTry::Read(const QString& text, bool again) {
    if (!on || pid == 0 || !runner.Attached() || (judge.Lines() >= AddCheck::Judge::Wanted && !again)) {
        return;
    }
    if (judge.Read(text, again)) {
        settle.start();
    }
}

void HookTry::Judge() {
    if (!on || pid == 0) {
        return;
    }
    const QString thread = judge.Thread();
    if (thread.isEmpty()) {
        if (judge.Lines() >= AddCheck::Judge::Wanted) {
            Next("its text was not the game's in three lines");
        }
        return;
    }
    title.engine = Hooks::KeyOf(engines.first());
    title.script.clear();
    title.codes.clear();
    title.threads = {thread};
    title.clean = {Lines::Suggested(judge.Pairs(thread)), {}};
    title.hooks = QStringLiteral("found");
    qInfo("hook try: %s reads %s", qPrintable(Hooks::NameOf(engines.first())), qPrintable(title.process));
    Stop();
    emit Learned();
}

QString HookTry::Said() const {
    if (!on || engines.isEmpty()) {
        return {};
    }
    const QString name = Hooks::NameOf(engines.first());
    if (fetch) {
        const QString size = Hooks::KitOf(QStringLiteral("luna")).size;
        return QStringLiteral("Downloading %1, %2 of %3").arg(name).arg(fetch->Bytes() / 1000000).arg(size);
    }
    if (pid == 0 || !runner.Attached()) {
        return QStringLiteral("Starting %1").arg(name);
    }
    return QStringLiteral("Trying %1, line %2 of %3").arg(name).arg(std::min(judge.Lines() + 1, AddCheck::Judge::Wanted)).arg(AddCheck::Judge::Wanted);
}

} // namespace Home
