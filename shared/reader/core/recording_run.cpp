// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <cstdio>
#include <format>
#include <fstream>
#include <memory>
#include <mutex>
#include <utility>
#include "reader/core/engine.h"
#include "reader/core/recording.h"
#include "reader/core/recording_run.h"
#include "reader/core/registers.h"

namespace Reader {

// ---- Recording ----

namespace {
/// The recording being made. The mutex is never held while the engine's lock is waited for: the
/// engine takes it while it holds its own.
std::mutex g_recording_mutex;
std::shared_ptr<Recorder> g_recording;
} // namespace

std::string StartRecording(const std::filesystem::path& path, const RecordedScript& script,
                           const std::function<void()>& reload) {
    if (script.name.empty()) {
        return "the game has no script";
    }
    StopRecording();
    const auto file = std::make_shared<std::ofstream>(path, std::ios::binary | std::ios::trunc);
    if (!*file) {
        return "the file cannot be written";
    }
    auto& engine = Engine::Instance();
    RecordingHeader header;
    header.game = engine.GameId();
    header.script = script.name;
    header.game_script = script.game_name;
    header.modules = engine.Modules();
    header.cpu = std::format("{} {} {:x}", Registers::Cpu.hook_alignment, Registers::Cpu.thumb_odd,
                             Registers::HighestAddress);
    // The recorder drops its sink at the end, which closes the file.
    const auto recorder = std::make_shared<Recorder>(header, [file](std::string_view text) {
        file->write(text.data(), static_cast<std::streamsize>(text.size()));
    });
    {
        std::scoped_lock lock{g_recording_mutex};
        g_recording = recorder;
    }
    // Between two frames, with the engine's lock held.
    engine.Post([recorder] {
        std::scoped_lock lock{g_recording_mutex};
        if (g_recording == recorder) { // not stopped before it began
            Engine::Instance().SetTrace(recorder);
        }
    });
    reload();
    return {};
}

bool StopRecording() {
    std::shared_ptr<Recorder> recorder;
    {
        std::scoped_lock lock{g_recording_mutex};
        recorder = std::exchange(g_recording, nullptr);
    }
    if (!recorder) {
        return false;
    }
    // Waits for the frame or hook that is running. Ends the recorder, unless the game's end did.
    auto& engine = Engine::Instance();
    engine.SetTrace(nullptr);
    recorder->Finish(engine.Frame()); // for one that never began: the trace was not set yet
    return true;
}

// ---- Replaying ----

namespace {

/// The processor of a recording, as the engine's hooks need it.
void SetRecordedCpu(const std::string& line) {
    reader_core_cpu cpu{"replay", 0, nullptr, 0, 1, 0, ~0ULL};
    unsigned alignment = 1;
    unsigned thumb = 0;
    unsigned long long highest = ~0ULL;
    if (std::sscanf(line.c_str(), "%u %u %llx", &alignment, &thumb, &highest) == 3) {
        cpu.hook_alignment = alignment;
        cpu.thumb_odd = thumb;
        cpu.highest_address = highest;
    }
    Registers::SetCpu(cpu);
}

/// Runs a hook with the registers the recording has for it.
void RunHook(u64 pc, const std::vector<Recording::Segment::RegisterValue>& registers) {
    std::vector<reader_core_register_name> names;
    std::vector<uint64_t> values;
    for (std::size_t i = 0; i < registers.size(); ++i) {
        names.push_back({registers[i].name.c_str(), static_cast<uint32_t>(i),
                         registers[i].is_float ? READER_CORE_REGISTER_FLOAT64 : READER_CORE_REGISTER_INTEGER, 64});
        values.push_back(registers[i].bits);
    }
    const reader_core_cpu kept = Registers::Cpu;
    Registers::Cpu.names = names.data();
    Registers::Cpu.name_count = static_cast<uint32_t>(names.size());
    Registers::Cpu.value_count = static_cast<uint32_t>(values.size());
    const reader_core_registers snapshot{pc, values.data(), static_cast<uint32_t>(values.size())};
    Engine::Instance().Dispatch(GuestRegisters{&snapshot});
    Registers::Cpu = kept;
}

} // namespace

ReplayReport ReplayRecording(std::string_view name, std::string_view content, const ReplayFiles& files) {
    ReplayReport report;
    const auto not_run = [&](const std::string& why) {
        report.text = std::format("NOT RUN  {}\n         {}\n", name, why);
        return report;
    };
    std::string error;
    const auto recording = ParseRecording(content, error);
    if (!recording) {
        return not_run(error);
    }
    ScriptChoice choice;
    choice.name = recording->header.script;
    const auto source = files(choice.name);
    if (!source) {
        return not_run("its script " + choice.name + " is not found");
    }
    choice.source = *source;
    choice.engine = ScriptHeader(choice.source, "engine");
    if (!recording->header.game_script.empty()) {
        choice.game_name = recording->header.game_script;
        const auto game_source = files(choice.game_name);
        if (!game_source) {
            return not_run("the game's file " + choice.game_name + " is not found");
        }
        choice.game_source = *game_source;
    }
    const std::string game = recording->header.game;
    SetRecordedCpu(recording->header.cpu);
    const ReplayResult result = Replay(
        Engine::Instance(), *recording, choice,
        [&](const std::string& data) { return files(game + "." + data); }, RunHook);
    if (!result.ran) {
        return not_run(result.error);
    }
    std::string scripts = choice.name;
    if (!choice.game_name.empty()) {
        scripts += " with " + choice.game_name;
    }
    const std::string note =
        result.unknown_reads == 0
            ? std::string{}
            : std::format("\n         the script now reads {} time(s) from places the recording does not have: "
                          "make the recording again",
                          result.unknown_reads);
    if (result.Same()) {
        report.verdict = ReplayReport::Verdict::Same;
        report.text = std::format("same     {} ({}, {} texts){}\n", name, scripts, recording->TextCount(), note);
    } else if (result.PartlySame()) {
        report.verdict = ReplayReport::Verdict::Partial;
        report.text = std::format("PARTIAL  {} ({}, {} texts)\n         the same as far as it goes, but the recording "
                                  "{}: make it again{}\n",
                                  name, scripts, recording->TextCount(),
                                  recording->truncated ? "stopped at its size limit" : "has no end", note);
    } else {
        report.verdict = ReplayReport::Verdict::Changed;
        std::size_t at = 0;
        while (at < result.recorded.size() && at < result.replayed.size() && result.recorded[at] == result.replayed[at]) {
            ++at;
        }
        const auto line = [at](const std::vector<std::string>& lines) {
            return at < lines.size() ? lines[at] : std::string{"(nothing more)"};
        };
        report.text = std::format("CHANGED  {} ({})\n         the first difference, after {} items that are the same\n"
                                  "         recorded: {}\n         now:      {}{}\n",
                                  name, scripts, at, line(result.recorded), line(result.replayed), note);
    }
    for (const std::string& output : result.replayed) {
        if (output.find(": t ") != std::string::npos) {
            report.texts.push_back(output);
        }
    }
    return report;
}

void ReplayTotals::Add(ReplayReport::Verdict verdict) {
    switch (verdict) {
    case ReplayReport::Verdict::Same:
        ++same;
        break;
    case ReplayReport::Verdict::Partial:
        ++partial;
        break;
    case ReplayReport::Verdict::Changed:
        ++changed;
        break;
    case ReplayReport::Verdict::NotRun:
        ++not_run;
        break;
    }
}

std::string ReplayTotals::Text() const {
    return std::format("{} the same, {} partial, {} changed, {} not run", same, partial, changed, not_run);
}

} // namespace Reader
