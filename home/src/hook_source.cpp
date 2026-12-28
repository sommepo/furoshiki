// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hook_source.h"

#include <algorithm>
#include <QDateTime>
#include "reader/core/audio_tap.h"
#include "hook_processes.h"
#include "hook_scripts.h"

namespace Home {

namespace {
qint64 AudioNow() {
    return Reader::AudioTap::Instance().IsEnabled() ? static_cast<qint64>(Reader::AudioTap::Instance().Position()) : -1;
}

ReaderApp::TextLine LineOf(const QString& text, const QString& speaker, qint64 sequence, qint64 audio) {
    ReaderApp::TextLine line;
    line.sequence = sequence;
    // Where it is in the computer's sound, as cards cut it (loopback_audio.h), from when the line began.
    line.audio_position = audio;
    line.channel = ReaderApp::ChannelDialogue();
    line.text = text;
    line.speaker = speaker;
    line.source_id = Lines::SourceId(text);
    return line;
}
} // namespace

HookSource::HookSource(QObject* parent) : ReaderUi::ReadingSource(parent) {
    settle.setSingleShot(true);
    settle.setInterval(static_cast<int>(Lines::Feed::SettleMs));
    connect(&settle, &QTimer::timeout, this, &HookSource::SettleAll);
    look.setInterval(1500);
    connect(&look, &QTimer::timeout, this, &HookSource::Look);
    connect(&runner, &Hooks::Runner::Line, this, &HookSource::Arrived);
    connect(&runner, &Hooks::Runner::Changed, this, [this] {
        reached = reached || runner.Attached();
        emit StatusChanged();
    });
    connect(&runner, &Hooks::Runner::Ended, this, [this](const QString& why) {
        if (running) {
            // An engine that never got into this process is tried again less and less often.
            failures = reached ? 0 : failures + 1;
            failed.start();
            // The game was closed, or the engine could not hold it: looked for again.
            waiting = why;
            look.start();
            emit StatusChanged();
        }
    });
}

ReaderUi::ReadingSource::About HookSource::Describe() const {
    return {QStringLiteral("hook"), Label(), false};
}

QString HookSource::Label() const {
    const auto engine = Hooks::EngineOf(title.engine);
    return QStringLiteral("TEXT HOOK · ") + (engine ? Hooks::LabelOf(*engine) : title.engine.toUpper());
}

bool HookSource::Start(const Lines::Title& title_, const QString& shared_, QString& error) {
    Stop();
    if (!Hooks::EngineOf(title_.engine)) {
        error = QStringLiteral("Couldn't read this game: its text hook \"%1\" isn't one Furoshiki knows. Add it again").arg(title_.engine);
        return false;
    }
    if (title_.process.isEmpty()) {
        error = QStringLiteral("%1 has no program to read from. Add it again").arg(title_.title);
        return false;
    }
    if (const QString removed = Hooks::Agent::RemovedModule(title_.script); !removed.isEmpty()) {
        error = removed;
        return false;
    }
    title = title_;
    shared = shared_;
    feeds.clear();
    raws.clear();
    pending_speaker.clear();
    pending_audio.clear();
    handed_audio.clear();
    waiting.clear();
    seen.reset();
    tried = 0;
    failures = 0;
    running = true;
    emit Began(title.id, title.title);
    Look();
    look.start();
    emit StatusChanged();
    return true;
}

void HookSource::Stop() {
    if (!running) {
        return;
    }
    look.stop();
    settle.stop();
    SettleAll();
    runner.Stop();
    running = false;
    emit Ended();
    emit StatusChanged();
}

void HookSource::Look() {
    if (!running || looking || runner.Running()) {
        return;
    }
    looking = true;
    Hooks::ProgramsAside(this, [this](const QList<Hooks::Program>& programs) {
        looking = false;
        if (running && !runner.Running()) {
            Found(Hooks::ProgramNamed(title.process, programs));
        }
    });
}

void HookSource::Found(const std::optional<Hooks::Program>& program) {
    seen = program;
    if (!program) {
        if (waiting.isEmpty()) {
            waiting = QStringLiteral("not running");
            emit StatusChanged();
        }
        return;
    }
    if (program->pid != tried) {
        tried = program->pid;
        failures = 0;
    } else if (failures > 0 && failed.elapsed() < Hooks::HookAgainAfterMs(failures)) {
        return;
    }
    reached = false;
    Hooks::Plan plan;
    plan.engine = *Hooks::EngineOf(title.engine);
    plan.pid = program->pid;
    plan.is32 = program->is32;
    plan.script = title.script;
    plan.codes = title.codes;
    plan.title = title.id;
    plan.shared = shared;
    QString error;
    waiting.clear(); // an engine that can't be started may say so while Start runs (Runner::Ended)
    if (!runner.Start(plan, error)) {
        waiting = error; // what is missing does not come by itself in a second
        failures = std::max(failures + 1, 3);
        failed.start();
    } else {
        feeds.clear();
        pending_speaker.clear();
        pending_audio.clear();
        handed_audio.clear();
    }
    emit StatusChanged();
}

QString HookSource::Status() const {
    if (!running) {
        return {};
    }
    if (runner.Running()) {
        return QStringLiteral("%1 · %2").arg(runner.Status(), title.process);
    }
    return QStringLiteral("waiting for %1%2").arg(title.process, waiting.isEmpty() || waiting == QStringLiteral("not running") ? QString() : QStringLiteral(" · ") + waiting);
}

QString HookSource::Said() const {
    if (!running) {
        return {};
    }
    if (runner.Running()) {
        return QStringLiteral("%1 · %2").arg(runner.Sentence(), title.process);
    }
    return waiting.isEmpty() || waiting == QStringLiteral("not running") ? QStringLiteral("Waiting for %1 to start").arg(title.process) : waiting;
}

bool HookSource::Chosen(const Hooks::Thread& thread) const {
    if (title.engine == QStringLiteral("agent")) {
        return true; // a script is one stream, and it is the choice
    }
    if (title.threads.contains(thread.key)) {
        return true;
    }
    // The thread's contexts are another's this time (a build of the game that moved its code
    // by less than 64 kB): the same hook is the same thread, where only one chosen thread has it.
    const QString hook = thread.key.section(QLatin1Char('|'), 0, 1);
    int same = 0;
    for (const QString& key : title.threads) {
        same += key.section(QLatin1Char('|'), 0, 1) == hook ? 1 : 0;
    }
    if (same != 1) {
        return false;
    }
    for (const QString& key : title.threads) {
        if (runner.Threads().end() != std::find_if(runner.Threads().begin(), runner.Threads().end(), [&](const Hooks::Thread& seen) { return seen.key == key; })) {
            return false; // the chosen one itself is there
        }
    }
    return true;
}

void HookSource::Arrived(const Hooks::Thread& thread, const QString& raw) {
    if (!running || !Chosen(thread)) {
        return;
    }
    constexpr qsizetype Kept = 12;
    if (!Lines::IsJunk(raw) && !raws.contains(raw)) {
        raws.append(raw);
        if (raws.size() > Kept) {
            raws.removeFirst();
        }
    }
    QString speaker;
    const QString text = Lines::Cleaned(title.clean, raw, &speaker);
    Lines::Feed& feed = feeds[thread.key];
    const bool was_pending = feed.HasPending();
    const qint64 now_audio = AudioNow();
    const QList<Lines::Feed::Out> flushed = feed.Take(text, QDateTime::currentMSecsSinceEpoch());
    for (const Lines::Feed::Out& out : flushed) {
        HandOver(thread.key, out);
    }
    if (feed.HasPending()) {
        if (!speaker.isEmpty()) {
            pending_speaker.insert(thread.key, speaker);
        }
        // Record when the first chunk of a new pending line arrived (not after later chunks settle).
        if (!was_pending || !flushed.isEmpty()) {
            pending_audio.insert(thread.key, now_audio);
        }
        settle.start();
    }
}

void HookSource::SettleAll() {
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (auto it = feeds.begin(); it != feeds.end(); ++it) {
        if (const auto out = it.value().Settle(now)) {
            HandOver(it.key(), *out);
        }
    }
}

void HookSource::HandOver(const QString& thread_key, const Lines::Feed::Out& out) {
    if (out.takes_back) {
        ReaderUi::ReaderSession::Instance().TakeBack(LineOf(*out.takes_back, {}, 0, -1));
    }
    const qint64 prev_audio = handed_audio.value(thread_key, -1);
    const qint64 pend_audio = pending_audio.contains(thread_key) ? pending_audio.take(thread_key) : -1;
    const qint64 audio = (out.takes_back && prev_audio >= 0) ? prev_audio
                                                             : (pend_audio >= 0 ? pend_audio : AudioNow());
    handed_audio.insert(thread_key, audio);
    emit Line(LineOf(out.text, pending_speaker.take(thread_key), ++sequence, audio));
}

} // namespace Home
