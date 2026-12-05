/* SPDX-FileCopyrightText: Reader fork contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * The libretro host's Vulkan side, on Android: for a core that asks for a Vulkan context
 * (RETRO_HW_CONTEXT_VULKAN; Azahar's, 2026-12-04). libretro_core.cpp keeps the game's thread,
 * the settings and where the picture goes; this file has the instance and the device (made by
 * the core where it gives a negotiation interface), a swapchain on each of the app's Surfaces,
 * and the core's finished picture copied into them (vkCmdBlitImage: no shader of the host's is
 * drawn here, so a core that wants the CRT picture draws it itself, as Azahar's renderer does).
 * Built only where READER_LIBRETRO_VULKAN is defined (the core's CMake says so).
 *
 * Everything here is called on the game's thread, except the queue's lock, which the core takes
 * from the threads it submits on.
 */

#pragma once

#include <cstdint>
#include <vector>

namespace ReaderLibretro::VulkanHost {

/// A place in a window or in a picture read back, in pixels from the top left.
struct Area {
    int x = 0, y = 0, width = 0, height = 0;
};

/// The instance, the device and the first window's swapchain. `negotiation` is what the core gave
/// with SET_HW_RENDER_CONTEXT_NEGOTIATION_INTERFACE (a retro_hw_render_context_negotiation_
/// interface_vulkan), or null; `window` an ANativeWindow. False when no picture can be made: Stop
/// is then still to be called.
bool Start(const void* negotiation, void* window);

/// What GET_HW_RENDER_INTERFACE answers (a retro_hw_render_interface_vulkan), null before Start.
const void* Interface();

/// The Surface of the first (0) or second (1) window now: null while the app has none. A new one
/// gets a swapchain; a size that changed gets another.
void FollowWindow(int which, void* window);

/// The window's size in pixels; false while it has no swapchain.
bool WindowSize(int which, int& width, int& height);

/// The part `part` (x, y, width, height as fractions, from the top left) of the core's picture,
/// which is `frame_width` by `frame_height`, into `to` of the window, the rest black, and shown.
/// With `frame_width` 0 (no picture yet) the window is black.
void Show(int which, const float part[4], const Area& to, int frame_width, int frame_height);

/// The same drawn into a picture of `width` by `height` and read back: RGBA, the top row first.
bool Read(const float part[4], const Area& to, int frame_width, int frame_height, int width, int height,
          std::vector<uint8_t>& pixels);

/// Everything let go, after the core has unloaded its game.
void Stop();

} // namespace ReaderLibretro::VulkanHost
