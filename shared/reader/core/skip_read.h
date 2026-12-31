// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <optional>
#include "reader/core/types.h"

namespace Reader {

/**
 * Runs a game through text that was read before and stops on the first line that was not
 * (reader/core/read_lines.h says which). The emulator runs as fast as it can and the confirm
 * button is pressed, as NextChoice does it, with one difference: NextChoice presses in a fixed
 * beat, and many scripts report a line only once it is typed out, so a press in that beat may
 * already have taken a new line away. Here a press goes only to a line that is on the screen and
 * known to be read. After it, the button waits until the next line has been reported.
 *
 * Knows nothing of the emulator: reader_emu.cpp does what it says, once a frame, and keeps the
 * engine quiet meanwhile (Engine::SkipFrom).
 */
class SkipRead {
public:
    enum class End {
        NewLine,   ///< A line that was not read before is on the screen
        Choice,    ///< A choice is on the screen
        NoText,    ///< Nothing was said for a long while (a film, the credits, a menu)
        UserInput, ///< The player pressed a button of the game's
        Stopped,   ///< The player asked to stop
        GameGone,  ///< The game stopped or a savestate was loaded
    };

    static constexpr u64 HeldFrames = 2;
    /// A line that is still up this long after a press takes another press: a game that reports a
    /// line as it begins to type wants one press to finish it and one to go on. Longer from the
    /// second on, for a script that notices late that the line has changed. A script that does not
    /// say when a line goes gets BlindFrames instead: its next line may be up and not reported yet.
    static constexpr u64 AgainFrames = 40;
    static constexpr u64 AgainLaterFrames = 60;
    /// With no line up, a press only after this long (4 seconds of the game's time): more than a
    /// line takes to be typed out and reported, and enough for a picture that waits for a press.
    static constexpr u64 BlindFrames = 60 * 4;
    /// Stops when no text at all came for this many frames (15 seconds of the game's time).
    static constexpr u64 NoTextFrames = 60 * 15;
    /// How long a new line's place on the screen is waited for before the run ends without it.
    static constexpr u64 PlaceFrames = 30;

    /// What the engine has seen of the run so far (Engine::Skipped).
    struct Seen {
        u64 choices{}; ///< Choices emitted since the game was loaded
        u64 texts{};   ///< Texts emitted since the game was loaded
        u64 unread{};  ///< Lines of this run that were not read before
        bool up{};     ///< The latest line is on the screen, as far as the script says
        bool placed{}; ///< And where it is there is known
    };

    void Begin(u64 frame, const Seen& seen);

    struct Step {
        bool press{};           ///< The confirm button down on this frame
        std::optional<End> end; ///< Set when it is over: let the button go
    };
    /// One frame of the game has passed: what to do now.
    Step OnFrame(u64 frame, const Seen& seen, bool user_input);
    /// Ends it from outside (the player, the game gone).
    void Cancel();

    [[nodiscard]] bool Running() const {
        return running;
    }
    /// Texts the game showed since Begin, the one it stopped on included.
    [[nodiscard]] u64 Passed() const {
        return passed;
    }

private:
    bool running{};
    u64 choices_at_start{};
    u64 texts_at_start{};
    u64 last_texts{};
    u64 last_text_frame{};
    u64 passed{};
    bool was_up{};
    /// Whether the script says that a line went, or reports the next one at once: known from the
    /// first line that goes, and doubted for the whole run after one report that came late.
    enum class Tells { NotKnown, AtOnce, Late } tells{};
    u64 pressed_at{};
    u64 held_until{};  ///< The button is down before this frame
    u64 next_press{};  ///< Not pressed before this frame
    u64 presses{};     ///< Since the latest text
    std::optional<u64> new_since; ///< The frame a line that was not read came on
};

} // namespace Reader
