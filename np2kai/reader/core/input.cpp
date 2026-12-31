// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// front.h: the controller as the PC-98's keyboard and mouse.
//
// A PC-98's mouse says only how far it moved, and each game keeps the place of its own cursor. The
// mouse is moved here until that cursor is where the pointer is. Most games ask the mouse driver for
// the place, and its answer is read: a game may keep the cursor inside a menu, or put it elsewhere.
// A press outside the menu is left out, because the game would take it for the nearest answer.
// Where a game does not ask, the place is added up from the moves, and a press far from it (a finger)
// first pushes the cursor into the top left corner, where it is known to be.

#include "front.h"
#include "mouse.h"

#include <algorithm>
#include <cmath>
#include <iterator>

extern "C" {
#include <compiler.h>
#include <keystat.h>
#include <mousemng.h>
}

namespace {

struct Key {
    unsigned button;
    unsigned char arrows, keypad; // the PC-98's key codes
};
constexpr Key Keys[] = {
    {RETRO_DEVICE_ID_JOYPAD_A, 0x1C, 0x1C},     // Return
    {RETRO_DEVICE_ID_JOYPAD_B, 0x00, 0x00},     // Esc
    {RETRO_DEVICE_ID_JOYPAD_X, 0x34, 0x34},     // Space
    {RETRO_DEVICE_ID_JOYPAD_R, 0x74, 0x74},     // Ctrl
    {RETRO_DEVICE_ID_JOYPAD_L2, 0x70, 0x70},    // Shift
    {RETRO_DEVICE_ID_JOYPAD_R2, 0x0F, 0x0F},    // Tab
    {RETRO_DEVICE_ID_JOYPAD_START, 0x62, 0x62}, // F1
    {RETRO_DEVICE_ID_JOYPAD_SELECT, 0x63, 0x63}, // F2
    {RETRO_DEVICE_ID_JOYPAD_UP, 0x3A, 0x43},
    {RETRO_DEVICE_ID_JOYPAD_DOWN, 0x3D, 0x4B},
    {RETRO_DEVICE_ID_JOYPAD_LEFT, 0x3B, 0x46},
    {RETRO_DEVICE_ID_JOYPAD_RIGHT, 0x3C, 0x48},
};

constexpr std::size_t FirstArrow = 8; // the keys before it may close a menu

constexpr int Width = 640, Height = 400;
constexpr int Step = 100;  // as far as a game reads in a frame at once
constexpr int Finger = 48; // a press further from the cursor than this is a finger's
constexpr int Lag = 3;     // frames until the driver's answer has a move in it
constexpr int Beside = 16; // a press this near to a menu's box is still for the menu
constexpr int Row = 16;    // a row of text: a lower box is no menu, but where a game puts its cursor away
constexpr int Known = 30;  // frames that the driver's last answer counts for
constexpr int Tries = 6;   // corrections of one move: a game may not let the cursor go there

struct State {
    int held[std::size(Keys)]; // the key code that is down, or -1
    int pointer_x, pointer_y;
    bool pointed;
    float x, y; // the game's cursor
    int homing;
    bool left_wanted, right_wanted, left, right;
    int click;  // frames that a press which has just arrived is still held
    int settle; // frames until the game has read the last move
    bool tap_left, tap_right;
    int told_x, told_y; // the driver's last answer
    int told_ago;       // frames since it, or Known
    int moved_ago;      // frames since the mouse was last moved
    int tries;
    int left_edge, right_edge, top_edge, bottom_edge; // the box that the game keeps its cursor in
    bool menu;    // AliceSoft's: a menu was opened, and nothing was pressed in it yet
    bool outside; // the press going on is not for the menu that is open
};
State g;
bool g_keypad = false;

struct Call {
    unsigned cs, ip;
    bool own_style; // AliceSoft's driver: the function is in AH, the place in BX and CX
};
Call g_call;

void WholeScreen() {
    g.left_edge = g.top_edge = 0;
    g.right_edge = Width - 1;
    g.bottom_edge = Height - 1;
}

/** Whether a place is well outside the menu that the game keeps its cursor in. */
bool OutsideMenu(int x, int y) {
    if (g.right_edge - g.left_edge < Row || g.bottom_edge - g.top_edge < Row) {
        return false; // a press anywhere goes on with the text
    }
    return x < g.left_edge - Beside || x > g.right_edge + Beside || y < g.top_edge - Beside || y > g.bottom_edge + Beside;
}

void Release(int& held) {
    if (held >= 0) {
        keystat_keyup(static_cast<REG8>(held));
        held = -1;
    }
}

void Button(bool wanted, bool& down, UINT press, UINT release) {
    if (wanted != down) {
        down = wanted;
        mousemng_buttonevent(wanted ? press : release);
    }
}

} // namespace

int ReaderMouseWaits = 0;

void ReaderMouseAsked(unsigned cs, unsigned ip, unsigned ax, unsigned cx, unsigned dx) {
    const bool own_style = (ax >> 8) == 3;
    if ((ax >> 8) == 6) {
        g.menu = true; // the box that the cursor is kept in; it stays when the menu has closed
    }
    // The usual driver: 0 starts it again, 10h and 11h set how far the cursor may go across and down.
    if (ax == 0) {
        WholeScreen();
    } else if (ax == 0x10 && cx <= dx) {
        g.left_edge = static_cast<int>(std::min<unsigned>(cx, Width - 1));
        g.right_edge = static_cast<int>(std::min<unsigned>(dx, Width - 1));
    } else if (ax == 0x11 && cx <= dx) {
        g.top_edge = static_cast<int>(std::min<unsigned>(cx, Height - 1));
        g.bottom_edge = static_cast<int>(std::min<unsigned>(dx, Height - 1));
    }
    if (ax == 3 || own_style) {
        g_call = {cs, ip, own_style};
        ReaderMouseWaits = 1;
    }
}

void ReaderMouseAnswered(unsigned cs, unsigned ip, unsigned bx, unsigned cx, unsigned dx) {
    if (cs != g_call.cs || ip != g_call.ip) {
        return; // another interrupt's end
    }
    ReaderMouseWaits = 0;
    const unsigned x = g_call.own_style ? bx : cx, y = g_call.own_style ? cx : dx;
    if (x < Width && y < Height) {
        g.told_x = static_cast<int>(x);
        g.told_y = static_cast<int>(y);
        g.told_ago = 0;
    }
}

void ReaderInputReset(void) {
    g = State{};
    g.told_ago = Known;
    WholeScreen();
    ReaderMouseWaits = 0;
    std::fill(std::begin(g.held), std::end(g.held), -1);
}

void ReaderInputKeypad(int keypad) {
    g_keypad = keypad != 0;
}

void ReaderInput(retro_input_state_t state) {
    const auto pad = [state](unsigned button) { return state(0, RETRO_DEVICE_JOYPAD, 0, button) != 0; };
    for (std::size_t i = 0; i < std::size(Keys); ++i) {
        const int code = g_keypad ? Keys[i].keypad : Keys[i].arrows;
        const bool down = pad(Keys[i].button);
        if (g.held[i] >= 0 && (!down || g.held[i] != code)) {
            Release(g.held[i]);
        }
        if (down && g.held[i] < 0) {
            keystat_keydown(static_cast<REG8>(code));
            g.menu = g.menu && i >= FirstArrow;
            g.held[i] = code;
        }
    }

    const bool told = g.told_ago < Known;
    if (told && g.told_ago == 0 && g.moved_ago >= Lag) {
        g.x = static_cast<float>(g.told_x);
        g.y = static_cast<float>(g.told_y);
    }
    g.told_ago = std::min(g.told_ago + 1, Known);
    g.moved_ago = std::min(g.moved_ago + 1, Known);

    // The pointer's place in the picture.
    const int x = std::clamp((state(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X) + 0x7FFF) * Width / 0xFFFF, 0, Width - 1);
    const int y = std::clamp((state(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y) + 0x7FFF) * Height / 0xFFFF, 0, Height - 1);
    const bool press = state(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_LEFT) != 0;
    const bool second = state(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_RIGHT) != 0;
    const bool began = (press && !g.left_wanted) || (second && !g.right_wanted);
    if (x != g.pointer_x || y != g.pointer_y || began) {
        g.pointed = true;
        g.tries = Tries;
    }
    g.pointer_x = x;
    g.pointer_y = y;
    if (began) {
        g.click = 5;
        g.outside = false;
        if (!told && std::hypot(g.x - static_cast<float>(x), g.y - static_cast<float>(y)) > Finger) {
            g.homing = Width / Step + 1;
        }
    }
    g.left_wanted = press;
    g.right_wanted = second;

    // The stick moves the mouse by itself.
    const auto stick = [state](unsigned axis) {
        const float value = static_cast<float>(state(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, axis)) / 0x7FFF;
        return std::abs(value) < 0.2f ? 0.0f : value * std::abs(value) * 10.0f;
    };
    const float stick_x = stick(RETRO_DEVICE_ID_ANALOG_X), stick_y = stick(RETRO_DEVICE_ID_ANALOG_Y);

    int dx = 0, dy = 0;
    bool arrived = true;
    if (g.homing > 0) {
        --g.homing;
        dx = dy = -Step;
        g.x = g.y = 0;
        arrived = false;
    } else if (stick_x != 0 || stick_y != 0) {
        g.pointed = false;
        dx = static_cast<int>(std::lround(stick_x));
        dy = static_cast<int>(std::lround(stick_y));
    } else if (g.pointed) {
        const auto way = [](int target, float at, int edge) {
            // At an edge the cursor is pushed against it: a game's cursor that strayed is right again.
            if (target <= 1) {
                return -Step / 4;
            }
            if (target >= edge - 2) {
                return Step / 4;
            }
            return std::clamp(target - static_cast<int>(std::lround(at)), -Step, Step);
        };
        dx = way(x, g.x, Width);
        dy = way(y, g.y, Height);
        arrived = std::abs(static_cast<float>(x) - g.x - static_cast<float>(dx)) < 1.5f || x <= 1 || x >= Width - 2;
        arrived = arrived && (std::abs(static_cast<float>(y) - g.y - static_cast<float>(dy)) < 1.5f || y <= 1 || y >= Height - 2);
        if (dx == 0 && dy == 0) {
            // Over when the driver has said so, or when the cursor cannot get any closer.
            if (!told || g.moved_ago > Lag) {
                g.pointed = false;
            } else {
                arrived = false;
            }
        } else if (told && g.moved_ago > Lag && g.tries-- <= 0) {
            dx = dy = 0;
            g.pointed = false;
            arrived = true;
            // The cursor is kept in a menu away from here. A press there would choose the nearest answer.
            const bool distant = std::hypot(g.x - static_cast<float>(x), g.y - static_cast<float>(y)) > Finger;
            // The second button closes a menu from anywhere.
            if ((g.menu && distant) || (g.tap_left && OutsideMenu(x, y))) {
                g.click = 0;
                g.outside = true;
            }
        } else if (told) {
            arrived = false;
        }
    }
    if (dx != 0 || dy != 0) {
        mousemng_sync(dx, dy);
        g.moved_ago = 0;
        g.x = std::clamp(g.x + static_cast<float>(dx), 0.0f, static_cast<float>(Width - 1));
        g.y = std::clamp(g.y + static_cast<float>(dy), 0.0f, static_cast<float>(Height - 1));
    }
    if (began) {
        g.tap_left = press;
        g.tap_right = second;
    }
    // A press waits until the cursor is there. A tap may be over by then: it is pressed all the same.
    if (!arrived) {
        g.settle = 2;
        return;
    }
    if (g.settle > 0) {
        --g.settle;
        return;
    }
    const bool pressing = g.click > 0;
    g.menu = g.menu && !pressing;
    g.click -= pressing ? 1 : 0;
    Button((press && !g.outside) || (pressing && g.tap_left) || pad(RETRO_DEVICE_ID_JOYPAD_Y) || pad(RETRO_DEVICE_ID_JOYPAD_L3), g.left,
           MOUSEMNG_LEFTDOWN, MOUSEMNG_LEFTUP);
    Button((second && !g.outside) || (pressing && g.tap_right) || pad(RETRO_DEVICE_ID_JOYPAD_L), g.right, MOUSEMNG_RIGHTDOWN, MOUSEMNG_RIGHTUP);
}
