// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Captures system audio directly (without OBS or virtual drivers) for Anki cards created from
// hooked or OCR titles, feeding interleaved stereo PCM into the reader's audio history
// (shared/reader/core/audio_tap.h) with silence padding to preserve timeline alignment.
// Uses WASAPI loopback on Windows and the default output monitor via the PulseAudio simple API
// (also supported by PipeWire) on Linux. Captures the full system mix, not only the game process.

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <future>
#include <memory>
#include <thread>

namespace Home {

/// The silence to add where no sound came until frame `due`: how many frames, never more than
/// `most`, what the audio history keeps, for a gap can be the hours the computer slept. `pushed`,
/// the frames there have been so far, takes in the whole gap, so that the history keeps time.
[[nodiscard]] inline std::size_t FillGap(unsigned long long& pushed, unsigned long long due, unsigned long long most) {
    const unsigned long long missing = due > pushed ? due - pushed : 0;
    pushed += missing;
    return static_cast<std::size_t>(std::min(missing, most));
}

class Loopback {
public:
    static Loopback& Instance();
    /// Waits a second at most for a recording that Stop let go of.
    ~Loopback();
    /// Starts audio loopback capture (idempotent). Returns false if capture cannot start.
    bool Start();
    /// Ends the recording. Returns at once: the thread sees it within a moment, or stays with a
    /// sound service that does not answer, and adds nothing more to the history either way.
    void Stop();
    [[nodiscard]] bool Running() const {
        return state && state->running.load();
    }

private:
    /// What the recording thread and this share. The thread keeps it alive: one that a sound
    /// service holds in a call that never returns is left behind by Stop.
    struct State {
        std::atomic<bool> running{true}, stop{false};
        std::promise<void> ended;
    };
    static void Run(State& state);
    std::thread worker;
    std::future<void> leaving; ///< The recording that was ended last
    std::shared_ptr<State> state;
};

} // namespace Home
