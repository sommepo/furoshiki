// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Recordings: what a script took in from a game during one session and what it put out, as a
// small text file, and the replay of one through a script with no game and no emulator.
//
// A recording holds only what the script asked for: the bytes of each memory read (written
// again only when they differ from the last read of the same place), the registers it read in
// its hooks, and the frames at which this happened. After each of these come the texts and
// layouts the script produced. A replay answers the script's reads from the file, runs every
// frame and hook in the recorded order, and compares what the script produces now with what
// it produced then.
//
// The file, one item a line:
//   furoshiki-recording 1
//   game ID                     the game's ID
//   script NAME.lua             the file loaded first (the game's own, or an engine script)
//   game-script NAME.lua        the game's own file, run after an engine script it uses
//   cpu ALIGN THUMB HIGHEST     the processor as hooks need it (hexadecimal HIGHEST)
//   module BASE SIZE BUILD NAME one line a module of the game (BUILD "-" when it has none)
//   load FRAME                  the script is loaded; what follows up to the next of
//   f FRAME                     load, f, h or s happened in it. f: the frame callbacks of FRAME
//   h PC [xN]                   the game came to the hooked address PC, once for all its handlers
//                               (N times in a row with nothing new read)
//   s                           a savestate was loaded
//   r ADDRESS SIZE HEX[+N]      a read returned these bytes, then N zero bytes ("-" for none)
//   g NAME BITS  |  g NAME f BITS    a register read in the hook: an integer, or a float's bits
//   p WIDTH HEIGHT              the picture's size as the script was told
//   t JSON                      a text the script emitted
//   l HASH COUNT WINDOW         a layout it showed: a hash of its rectangles, how many glyphs
//   c WINDOW                    a layout it closed
//   end FRAME                   the last frame of the session: the recording is whole
//   truncated                   the size limit was reached: the recording stops here, with no end
// Numbers are hexadecimal except FRAME, SIZE, COUNT, N, WIDTH and HEIGHT.

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "reader/core/engine.h"

namespace Reader {

/// What a recording says before its first event.
struct RecordingHeader {
    std::string game;
    std::string script;      ///< ScriptChoice::name
    std::string game_script; ///< ScriptChoice::game_name, or empty
    std::string cpu;         ///< "ALIGN THUMB HIGHEST", or empty when the app has no such thing
    std::vector<Module> modules;
};

/// Writes a recording as the engine reports what the script does (Engine::SetTrace).
class Recorder final : public ScriptTrace {
public:
    using Sink = std::function<void(std::string_view text)>;
    /// `limit`: after this many bytes nothing more is written but a line "truncated".
    Recorder(const RecordingHeader& header, Sink sink, std::size_t limit = 16 * 1024 * 1024);
    /// Writes what is pending and the line "end", and lets go of the sink. Nothing is written
    /// after it.
    void Finish(u64 frame);
    [[nodiscard]] bool Truncated() const {
        return truncated;
    }

    void Loaded(u64 frame) override;
    void Frame(u64 frame) override;
    void Hook(u64 pc, u64 frame) override;
    void StateLoaded(u64 frame) override;
    void Read(u64 address, std::size_t size, const std::string& bytes) override;
    void Register(std::string_view name, bool is_float, u64 bits) override;
    void Picture(u32 width, u32 height) override;
    void Text(const TextEvent& event) override;
    void Layout(const TextLayout& layout) override;
    void Closed(const std::string& window) override;
    void Ended(u64 frame) override {
        Finish(frame);
    }

private:
    void Write(const std::string& line);
    void Content(const std::string& line);
    void FlushHooks();
    void Marker(u64 frame);

    Sink sink;
    std::size_t limit;
    std::size_t written{};
    bool truncated{};
    bool finished{};
    bool loaded{};
    u64 marked_frame{~0ULL}; ///< The frame of the last "f" line
    u64 load_frame{~0ULL};   ///< The frame the script was loaded in
    bool frame_pending{};    ///< Frame callbacks are running and their "f" line is not written
    u64 pending_frame{};
    u64 hook_pc{};
    u32 hook_run{};    ///< Hooks at hook_pc that ran with nothing to write and are not written
    bool hook_open{};  ///< The running hook's "h" line is written
    std::map<std::pair<u64, std::size_t>, std::string> reads;
    std::map<std::pair<u64, std::string>, std::pair<bool, u64>> registers;
    std::optional<std::pair<u32, u32>> picture;
    std::map<std::string, std::string> layouts;
};

/// A recording read back.
struct Recording {
    struct Segment {
        enum class Kind { Load, Frame, Hook, State };
        Kind kind{};
        u64 frame{}; ///< Load and Frame: theirs. Hook and State: the frame they happened in
        u64 pc{};
        u32 count{1};
        struct RegisterValue {
            std::string name;
            bool is_float{};
            u64 bits{};
        };
        std::vector<RegisterValue> registers;
        struct ReadValue {
            u64 address{};
            std::size_t size{};
            std::string bytes;
        };
        std::vector<ReadValue> reads;
        std::optional<std::pair<u32, u32>> picture;
        std::vector<std::string> outputs; ///< The "t", "l" and "c" lines as written
    };
    RecordingHeader header;
    std::vector<Segment> segments;
    u64 end_frame{};
    bool truncated{};
    /// The "end" line is there: the session was recorded to its end. A file cut short and a
    /// truncated one have none.
    bool complete{};

    /// Every output with its frame, "frame N: LINE", in order.
    [[nodiscard]] std::vector<std::string> Outputs() const;
    /// How many texts it holds (its "t" lines).
    [[nodiscard]] std::size_t TextCount() const;
};

/// Reads a recording's text. Nothing, and why in `error`, when it is not one. A last line without
/// its line break was cut while it was written: it is left out, and the recording is not complete.
[[nodiscard]] std::optional<Recording> ParseRecording(std::string_view text, std::string& error);

/// What a replay found.
struct ReplayResult {
    bool ran{};         ///< The script loaded and the recording was played to its end
    std::string error;  ///< Why not
    std::vector<std::string> recorded; ///< Recording::Outputs of the recording
    std::vector<std::string> replayed; ///< And of what the script produced now
    /// Reads the script made of places the recording has nothing for: the script reads other
    /// memory than it did when the recording was made, and the replay cannot answer for it.
    std::size_t unknown_reads{};
    bool complete{}; ///< Recording::complete
    /// The whole recording gave the same output.
    [[nodiscard]] bool Same() const {
        return ran && complete && recorded == replayed;
    }
    /// The recording is not complete, and gave the same output as far as it goes.
    [[nodiscard]] bool PartlySame() const;
};

/**
 * Plays `recording` through the script in `choice` on `engine`, which must not be running a
 * game: the engine runs detached for the time of the call. `data` answers reader.data(NAME).
 * `dispatch` runs the hook at `pc` once with these registers (the app knows its processor's
 * registers; the engine's Dispatch takes them). It may be empty for a recording without hooks.
 */
using ReplayDispatch =
    std::function<void(u64 pc, const std::vector<Recording::Segment::RegisterValue>& registers)>;
[[nodiscard]] ReplayResult Replay(Engine& engine, const Recording& recording,
                                  const ScriptChoice& choice, Engine::DataProvider data,
                                  const ReplayDispatch& dispatch);

} // namespace Reader
