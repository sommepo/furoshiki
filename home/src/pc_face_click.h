// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <algorithm>
#include <cstdint>
#include <optional>

namespace Home {

/// Turns controller face-button presses into left mouse clicks for PC engine cores (System 4, BGI,
/// etc.). Tracks the last normalized pointer position on the game picture (defaulting just off
/// exact centre so engines that ignore an initial (0, 0) pointer delta still place the cursor near
/// the centre) and holds each click for at least MinHoldMs so games that poll input once a frame
/// do not miss quick taps.
class PcFaceClick {
public:
    static constexpr std::uint32_t LeftPressed = 1u; ///< Matches READER_CORE_POINTER_PRESSED
    static constexpr std::int64_t MinHoldMs = 80;
    /// Default pointer position before any mouse movement: near centre, non-zero in libretro's
    /// signed -0x7FFF..0x7FFF pointer space so cores like OpenBGI update their cursor position on
    /// the very first click.
    static constexpr float DefaultX = 0.5f;
    static constexpr float DefaultY = 0.501f;

    void Reset() {
        x = DefaultX;
        y = DefaultY;
        pointer_flags = 0;
        button_down = false;
        active = false;
        hold_until_ms = 0;
    }

    /// Records the latest real pointer position and button flags on screen 0, returning the flags
    /// to forward to the core (keeping the left button held while a face-button click is active).
    [[nodiscard]] std::uint32_t OnPointer(float nx, float ny, std::uint32_t flags) {
        x = std::clamp(nx, 0.0f, 1.0f);
        y = std::clamp(ny, 0.0f, 1.0f);
        pointer_flags = flags;
        return pointer_flags | (active ? LeftPressed : 0u);
    }

    /// Updates from whether any game-bound face button is currently held down at timestamp now_ms.
    /// Returns the pointer flags to send to the core when the pressed state changes, or nullopt.
    [[nodiscard]] std::optional<std::uint32_t> Update(bool face_down, std::int64_t now_ms) {
        if (face_down) {
            if (!button_down) {
                button_down = true;
                hold_until_ms = now_ms + MinHoldMs;
                if (!active) {
                    active = true;
                    return pointer_flags | LeftPressed;
                }
            }
            return std::nullopt;
        }
        button_down = false;
        if (active && now_ms >= hold_until_ms) {
            active = false;
            return pointer_flags;
        }
        return std::nullopt;
    }

    /// Immediately ends an active face-button click (for example when a menu opens or the game
    /// stops). Returns the pointer flags to send to the core if a click was active.
    [[nodiscard]] std::optional<std::uint32_t> Release() {
        button_down = false;
        if (!active) {
            return std::nullopt;
        }
        active = false;
        return pointer_flags;
    }

    [[nodiscard]] bool Active() const {
        return active;
    }

    [[nodiscard]] float X() const {
        return x;
    }

    [[nodiscard]] float Y() const {
        return y;
    }

private:
    float x{DefaultX};
    float y{DefaultY};
    std::uint32_t pointer_flags{0};
    bool button_down{false};
    bool active{false};
    std::int64_t hold_until_ms{0};
};

} // namespace Home
