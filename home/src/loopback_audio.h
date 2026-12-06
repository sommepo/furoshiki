// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Captures system audio directly (without OBS or virtual drivers) for Anki cards created from
// hooked or OCR titles, feeding interleaved stereo PCM into the reader's audio history
// (shared/reader/core/audio_tap.h) with silence padding to preserve timeline alignment.
// Uses WASAPI loopback on Windows and the default output monitor via the PulseAudio simple API
// (also supported by PipeWire) on Linux. Captures the full system mix, not only the game process.

#pragma once

#include <atomic>
#include <thread>

namespace Home {

class Loopback {
public:
    static Loopback& Instance();
    ~Loopback();
    /// Starts audio loopback capture (idempotent). Returns false if capture cannot start.
    bool Start();
    void Stop();
    [[nodiscard]] bool Running() const {
        return running.load();
    }

private:
    void Run();
    std::thread worker;
    std::atomic<bool> running{false}, stop{false};
};

} // namespace Home
