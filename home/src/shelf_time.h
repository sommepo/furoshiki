// The shelf's time step (shelf_page.inc, PaintShelf): how much time one frame moves what glides.
#pragma once

#include <algorithm>

namespace Home {

/// `since`: seconds since the last frame was drawn. `moved`: something was still gliding when
/// that frame was drawn. `frame_cost_ms`: what a frame takes to draw here, evened out.
///
/// In a move a step is the time that passed, so that a machine that draws slowly shows fewer
/// frames of the move and never a longer one; at most a quarter of a second (a window that was
/// out of sight, a stall), in which any glide is all but at its end. Until 2026-12-04 a frame
/// that came more than 50 ms after the last counted as a sixtieth of a second: where a frame
/// took 100 ms to draw, a change of tab of a third of a second took two seconds.
///
/// The first frame of a move, after the page stood still, is one frame on and not the time since
/// the last frame (else it ate a tenth of a second of every glide's start): as long as a frame
/// takes to draw here, since it is seen only once it is drawn, and no less than a sixtieth.
[[nodiscard]] inline double ShelfTimeStep(double since, bool moved, double frame_cost_ms) {
    if (moved) {
        return std::clamp(since, 0.0, 0.25);
    }
    const double a_frame = std::clamp(frame_cost_ms / 1000, 1.0 / 60, 0.25);
    return std::max(a_frame, since > 0.05 ? 0.0 : since);
}

} // namespace Home
