// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Recordings (reader/core/recording.h) as the apps use them: the running game's script recorded
// to a file, and one recording replayed and reported. The desktop program, the Android app and
// reader-replay all call these. Built where the processor is known at run time (the
// registers.h of home/engine).

#include <cstddef>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Reader {

/// The running game's script, as the app chose it.
struct RecordedScript {
    std::string name;      ///< ScriptChoice::name
    std::string game_name; ///< ScriptChoice::game_name, or empty
};

/**
 * Records the running game's script to `file` from the next frame on. `reload` has the app load
 * the same script again, posted to the engine (Engine::Post): it runs right after the recording
 * has begun, so that a recording starts with the load of the script. A recording that is
 * already being made ends first. Returns why it cannot be done, or nothing.
 */
[[nodiscard]] std::string StartRecording(const std::filesystem::path& file, const RecordedScript& script,
                                         const std::function<void()>& reload);

/// Ends the recording: its file is whole and closed when this returns, also while the game is
/// paused. False when none was being made. A recording ends by itself with its game.
bool StopRecording();

/// What a replay of one recording found, for a person to read.
struct ReplayReport {
    enum class Verdict { Same, Partial, Changed, NotRun };
    Verdict verdict{Verdict::NotRun};
    /// "same     NAME (SCRIPT, N texts)", "CHANGED  NAME (SCRIPT)" with the first difference,
    /// "PARTIAL  ..." or "NOT RUN  ..." with why: one line or more, each with its line break.
    std::string text;
    std::vector<std::string> texts; ///< Every text the script produced now, "frame N: t JSON"
};

/// Reads a script (<ID>.lua) or a script's data file (<ID>.NAME) by its file name.
using ReplayFiles = std::function<std::optional<std::string>(const std::string& name)>;

/// Plays the recording `content` (shown as `name`) through its script, found with `files`, on
/// this process's engine, which must not have a game.
[[nodiscard]] ReplayReport ReplayRecording(std::string_view name, std::string_view content, const ReplayFiles& files);

/// How many recordings ended in each way, and the line that says so.
struct ReplayTotals {
    int same{};
    int partial{};
    int changed{};
    int not_run{};
    void Add(ReplayReport::Verdict verdict);
    [[nodiscard]] bool AllSame() const {
        return partial == 0 && changed == 0 && not_run == 0;
    }
    [[nodiscard]] std::string Text() const;
};

} // namespace Reader
