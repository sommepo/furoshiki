// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// reader-replay: plays recordings (reader/core/recording.h) through their scripts with no game
// and no emulator, and says which scripts no longer produce what was recorded.
//
//   reader-replay [--scripts DIR]... [--show] PATH...
//
// Each PATH is a recording (*.rec) or a folder searched for them, folders inside it too. A
// recording's script is looked for by its file name: beside the recording first, then under
// every folder given (PATH folders and --scripts ones). Data a script asks for
// (reader.data("NAME"), the file <ID>.NAME) is looked for in the same way.
//
// One line a recording: "same", "CHANGED" with the first difference, "PARTIAL" for a recording
// with no end (cut short, or stopped at its size limit) that gave the same output as far as it
// goes, or "NOT RUN" with why. --show prints every text of a recording as the script produces it
// now. The exit status is 0 when every recording is whole and gave the same output, 1 when one
// did not, 2 for a wrong command.

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>
#include <string>
#include <vector>
#include "reader/core/engine.h"
#include "reader/core/recording.h"
#include "reader/core/registers.h"

namespace fs = std::filesystem;

namespace {

std::optional<std::string> ReadFile(const fs::path& path) {
    std::ifstream file{path, std::ios::binary};
    if (!file) {
        return std::nullopt;
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

/// Every file under the folders, by its name: the first found wins.
struct Files {
    std::map<std::string, fs::path> by_name;
    void Add(const fs::path& folder) {
        std::error_code error;
        std::vector<fs::path> found;
        for (fs::recursive_directory_iterator it{folder, fs::directory_options::skip_permission_denied, error}, end;
             !error && it != end; it.increment(error)) {
            if (it->is_regular_file(error)) {
                found.push_back(it->path());
            }
        }
        std::sort(found.begin(), found.end());
        for (const fs::path& path : found) {
            by_name.emplace(path.filename().string(), path);
        }
    }
    [[nodiscard]] std::optional<std::string> Read(const fs::path& beside, const std::string& name) const {
        if (name.empty() || name.find('/') != std::string::npos || name.find('\\') != std::string::npos) {
            return std::nullopt;
        }
        if (auto text = ReadFile(beside / name)) {
            return text;
        }
        const auto known = by_name.find(name);
        return known == by_name.end() ? std::nullopt : ReadFile(known->second);
    }
};

/// The processor of a recording, as the engine's hooks need it, and a hook run with the
/// registers the recording has for it.
void SetCpu(const std::string& line) {
    reader_core_cpu cpu{"replay", 0, nullptr, 0, 1, 0, ~0ULL};
    unsigned alignment = 1;
    unsigned thumb = 0;
    unsigned long long highest = ~0ULL;
    if (std::sscanf(line.c_str(), "%u %u %llx", &alignment, &thumb, &highest) == 3) {
        cpu.hook_alignment = alignment;
        cpu.thumb_odd = thumb;
        cpu.highest_address = highest;
    }
    Reader::Registers::SetCpu(cpu);
}

void RunHook(std::uint64_t pc, const std::vector<Reader::Recording::Segment::RegisterValue>& registers) {
    std::vector<reader_core_register_name> names;
    std::vector<std::uint64_t> values;
    for (std::size_t i = 0; i < registers.size(); ++i) {
        names.push_back({registers[i].name.c_str(), static_cast<uint32_t>(i),
                         registers[i].is_float ? READER_CORE_REGISTER_FLOAT64 : READER_CORE_REGISTER_INTEGER, 64});
        values.push_back(registers[i].bits);
    }
    const reader_core_cpu kept = Reader::Registers::Cpu;
    reader_core_cpu cpu = kept;
    cpu.names = names.data();
    cpu.name_count = static_cast<uint32_t>(names.size());
    cpu.value_count = static_cast<uint32_t>(values.size());
    Reader::Registers::Cpu = cpu;
    const reader_core_registers snapshot{pc, values.data(), static_cast<uint32_t>(values.size())};
    Reader::Engine::Instance().Dispatch(Reader::GuestRegisters{&snapshot});
    Reader::Registers::Cpu = kept;
}

struct Totals {
    int same{};
    int partial{};
    int changed{};
    int not_run{};
};

void ReplayOne(const fs::path& path, const Files& files, bool show, Totals& totals) {
    const std::string shown = path.string();
    const auto not_run = [&](const std::string& why) {
        std::printf("NOT RUN  %s\n         %s\n", shown.c_str(), why.c_str());
        ++totals.not_run;
    };
    const auto text = ReadFile(path);
    if (!text) {
        return not_run("the file cannot be read");
    }
    std::string error;
    const auto recording = Reader::ParseRecording(*text, error);
    if (!recording) {
        return not_run(error);
    }
    const fs::path beside = path.parent_path();
    Reader::ScriptChoice choice;
    choice.name = recording->header.script;
    const auto source = files.Read(beside, choice.name);
    if (!source) {
        return not_run("its script " + choice.name + " is not found");
    }
    choice.source = *source;
    choice.engine = Reader::ScriptHeader(choice.source, "engine");
    if (!recording->header.game_script.empty()) {
        choice.game_name = recording->header.game_script;
        const auto game_source = files.Read(beside, choice.game_name);
        if (!game_source) {
            return not_run("the game's file " + choice.game_name + " is not found");
        }
        choice.game_source = *game_source;
    }
    SetCpu(recording->header.cpu);
    const std::string game = recording->header.game;
    const Reader::ReplayResult result = Reader::Replay(
        Reader::Engine::Instance(), *recording, choice,
        [&](const std::string& name) { return files.Read(beside, game + "." + name); }, RunHook);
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
            : "\n         the script now reads " + std::to_string(result.unknown_reads) +
                  " time(s) from places the recording does not have: make the recording again";
    if (result.Same()) {
        std::printf("same     %s (%s, %zu texts)%s\n", shown.c_str(), scripts.c_str(), recording->TextCount(),
                    note.c_str());
        ++totals.same;
    } else if (result.PartlySame()) {
        std::printf("PARTIAL  %s (%s, %zu texts)\n         the same as far as it goes, but the recording %s: "
                    "make it again%s\n",
                    shown.c_str(), scripts.c_str(), recording->TextCount(),
                    recording->truncated ? "stopped at its size limit" : "has no end", note.c_str());
        ++totals.partial;
    } else {
        std::size_t at = 0;
        while (at < result.recorded.size() && at < result.replayed.size() && result.recorded[at] == result.replayed[at]) {
            ++at;
        }
        const auto line = [at](const std::vector<std::string>& lines) {
            return at < lines.size() ? lines[at] : std::string{"(nothing more)"};
        };
        std::printf("CHANGED  %s (%s)\n         the first difference, after %zu items that are the same\n"
                    "         recorded: %s\n         now:      %s%s\n",
                    shown.c_str(), scripts.c_str(), at, line(result.recorded).c_str(), line(result.replayed).c_str(),
                    note.c_str());
        ++totals.changed;
    }
    if (show) {
        for (const std::string& output : result.replayed) {
            if (output.find(": t ") != std::string::npos) {
                std::printf("         %s\n", output.c_str());
            }
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    std::vector<fs::path> recordings;
    Files files;
    bool show = false;
    for (int i = 1; i < argc; ++i) {
        const std::string argument = argv[i];
        if (argument == "--show") {
            show = true;
        } else if (argument == "--scripts" && i + 1 < argc) {
            files.Add(argv[++i]);
        } else if (argument.starts_with("--")) {
            std::fprintf(stderr, "reader-replay [--scripts DIR]... [--show] PATH...\n");
            return 2;
        } else if (fs::is_directory(argument)) {
            files.Add(argument);
            std::error_code error;
            for (fs::recursive_directory_iterator it{argument, fs::directory_options::skip_permission_denied, error}, end;
                 !error && it != end; it.increment(error)) {
                if (it->is_regular_file(error) && it->path().extension() == ".rec") {
                    recordings.push_back(it->path());
                }
            }
        } else {
            recordings.push_back(argument);
        }
    }
    if (recordings.empty()) {
        std::fprintf(stderr, "no recording (*.rec) given or found\n");
        return 2;
    }
    std::sort(recordings.begin(), recordings.end());
    recordings.erase(std::unique(recordings.begin(), recordings.end()), recordings.end());
    Totals totals;
    for (const fs::path& path : recordings) {
        ReplayOne(path, files, show, totals);
    }
    std::printf("%d the same, %d partial, %d changed, %d not run\n", totals.same, totals.partial, totals.changed,
                totals.not_run);
    return totals.partial == 0 && totals.changed == 0 && totals.not_run == 0 ? 0 : 1;
}
