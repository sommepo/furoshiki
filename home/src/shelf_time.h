// Time step calculation for shelf animations (shelf_page.inc, PaintShelf).
#pragma once

#include <algorithm>

namespace Home {

/// Computes the animation time step in seconds.
/// `since`: seconds since the previous frame.
/// `moved`: whether any animation was active on the previous frame.
/// `frame_cost_ms`: smoothed frame draw time in milliseconds.
///
/// While animating, steps by real elapsed time (clamped to 0.25 s to cap window-hidden stalls) so
/// slower hardware drops frames instead of stretching transitions. Previously, frames slower than
/// 50 ms were clamped to 1/60 s, turning a 330 ms transition into 2 seconds at 100 ms/frame.
///
/// On the first frame after being idle, steps by the smoothed frame cost (at least 1/60 s) rather
/// than the idle interval so the start of an animation is not skipped.
[[nodiscard]] inline double ShelfTimeStep(double since, bool moved, double frame_cost_ms) {
    if (moved) {
        return std::clamp(since, 0.0, 0.25);
    }
    const double a_frame = std::clamp(frame_cost_ms / 1000, 1.0 / 60, 0.25);
    return std::max(a_frame, since > 0.05 ? 0.0 : since);
}

} // namespace Home
