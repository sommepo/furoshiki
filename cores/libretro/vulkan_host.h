/* SPDX-FileCopyrightText: Reader fork contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 * Android Vulkan backend for the libretro host, supporting cores that request a Vulkan context
 * (RETRO_HW_CONTEXT_VULKAN, such as Azahar). libretro_core.cpp manages the emulation thread,
 * settings, and layout; this module owns the Vulkan instance and device (created via the core's
 * negotiation interface if provided), per-Surface swapchains, and frame presentation via
 * vkCmdBlitImage (no host shaders are run, so cores needing CRT effects draw them directly).
 * Compiled only when READER_LIBRETRO_VULKAN is defined.
 *
 * All functions must be called from the emulation thread, except queue locking invoked by core
 * submission threads.
 */

#pragma once

#include <cstdint>
#include <vector>

namespace ReaderLibretro::VulkanHost {

/// Rectangle in window or readback image coordinates, in pixels from the top-left.
struct Area {
    int x = 0, y = 0, width = 0, height = 0;
};

/// Initializes the Vulkan instance, device, and primary window swapchain. `negotiation` is the
/// core's retro_hw_render_context_negotiation_interface_vulkan (or null); `window` is an
/// ANativeWindow. Returns false on failure (Stop must still be called).
bool Start(const void* negotiation, void* window);

/// Returns the retro_hw_render_interface_vulkan for GET_HW_RENDER_INTERFACE, or null before Start.
const void* Interface();

/// Updates the active ANativeWindow for window 0 or 1 (null if detached), recreating the swapchain
/// when the surface or dimensions change.
void FollowWindow(int which, void* window);

/// Retrieves the current swapchain dimensions in pixels; returns false if no swapchain exists.
bool WindowSize(int which, int& width, int& height);

/// Blits the normalized sub-rectangle `part` ({x, y, width, height} from top-left) of a
/// `frame_width`x`frame_height` frame into `to` on window `which`, clearing the rest to black.
/// Clears the window to black when `frame_width` is 0.
void Show(int which, const float part[4], const Area& to, int frame_width, int frame_height);

/// Renders the same sub-rectangle into an offscreen RGBA image (`width`x`height`, top row first)
/// and reads it back into `pixels`.
bool Read(const float part[4], const Area& to, int frame_width, int frame_height, int width, int height,
          std::vector<uint8_t>& pixels);

/// Releases all Vulkan resources; call after unloading the game.
void Stop();

} // namespace ReaderLibretro::VulkanHost
