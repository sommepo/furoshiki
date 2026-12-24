// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "pc_keys.h"
#include <cstddef>
#include <iterator>
#include "reader/desktop/steam_bridge.h"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Home::PcKeys {

namespace Bridge = ReaderApp::SteamBridge;

namespace {

/// The stick past this is a press, as the menus have it; it lets go again under the second.
constexpr int StickPress = 18000, StickLet = 9000, TriggerPress = 16000;

struct Key {
    unsigned short vk;
    bool extended; ///< An arrow or a page key: one of the keys beside the letters
};

/// The table's keys, in the order of the bits of `down`.
constexpr Key Keys[] = {
    {0x26, true},  // Up
    {0x28, true},  // Down
    {0x25, true},  // Left
    {0x27, true},  // Right
    {0x0D, false}, // Enter
    {0x1B, false}, // Escape
    {0x20, false}, // Space
    {0x21, true},  // Page Up
    {0x22, true},  // Page Down
    {0x11, false}, // Ctrl (the left one)
};
enum : int { Up, Down, Left, Right, Enter, Escape, Space, PageUp, PageDown, Ctrl };

void Send([[maybe_unused]] const Key& key, [[maybe_unused]] bool press) {
#if defined(_WIN32)
    // By the key's scan code as well as its name: a game that reads the keyboard through
    // DirectInput or raw input sees the scan code, one that reads messages the name.
    INPUT input{};
    input.type = INPUT_KEYBOARD;
    input.ki.wVk = key.vk;
    input.ki.wScan = static_cast<WORD>(MapVirtualKeyW(key.vk, MAPVK_VK_TO_VSC));
    input.ki.dwFlags = (key.extended ? KEYEVENTF_EXTENDEDKEY : 0) | (press ? 0 : KEYEVENTF_KEYUP);
    SendInput(1, &input, sizeof(input));
#endif
}

} // namespace

bool WindowInFront([[maybe_unused]] quintptr window) {
#if defined(_WIN32)
    if (window == 0) {
        return false;
    }
    const HWND front = GetForegroundWindow();
    return front != nullptr && GetAncestor(front, GA_ROOT) == GetAncestor(reinterpret_cast<HWND>(window), GA_ROOT);
#else
    return false;
#endif
}

bool InFront([[maybe_unused]] qint64 pid) {
#if defined(_WIN32)
    if (pid <= 0) {
        return false;
    }
    const HWND front = GetForegroundWindow();
    if (front == nullptr) {
        return false;
    }
    DWORD owner = 0;
    GetWindowThreadProcessId(front, &owner);
    return owner != 0 && static_cast<qint64>(owner) == pid;
#else
    return false;
#endif
}

Player::~Player() {
    Play(0, nullptr, false);
}

void Player::Play(std::uint32_t buttons, const int* axes, bool on) {
    std::uint32_t want = 0;
    if (on) {
        const auto pressed = [buttons](int button) { return (buttons & (1U << button)) != 0; };
        // The left stick as the d-pad: a press past StickPress, held until it is back under StickLet.
        const auto stick = [this, axes](int axis, int less, int more) {
            const int value = axes != nullptr ? axes[axis] : 0;
            const bool was_less = (down & (1U << less)) != 0, was_more = (down & (1U << more)) != 0;
            std::uint32_t out = 0;
            if (value < -StickPress || (was_less && value < -StickLet)) {
                out |= 1U << less;
            }
            if (value > StickPress || (was_more && value > StickLet)) {
                out |= 1U << more;
            }
            return out;
        };
        want |= stick(Bridge::LeftX, Left, Right) | stick(Bridge::LeftY, Up, Down);
        want |= pressed(Bridge::DpadUp) ? 1U << Up : 0;
        want |= pressed(Bridge::DpadDown) ? 1U << Down : 0;
        want |= pressed(Bridge::DpadLeft) ? 1U << Left : 0;
        want |= pressed(Bridge::DpadRight) ? 1U << Right : 0;
        want |= pressed(Bridge::A) ? 1U << Enter : 0;
        want |= pressed(Bridge::B) || pressed(Bridge::Start) ? 1U << Escape : 0;
        want |= pressed(Bridge::X) ? 1U << Space : 0;
        want |= pressed(Bridge::LeftShoulder) ? 1U << PageUp : 0;
        want |= pressed(Bridge::RightShoulder) ? 1U << PageDown : 0;
        want |= axes != nullptr && axes[Bridge::RightTrigger] > TriggerPress ? 1U << Ctrl : 0;
    }
    for (std::size_t i = 0; i < std::size(Keys); ++i) {
        const std::uint32_t bit = 1U << i;
        if ((want & bit) != (down & bit)) {
            Send(Keys[i], (want & bit) != 0);
        }
    }
    down = want;
}

} // namespace Home::PcKeys
