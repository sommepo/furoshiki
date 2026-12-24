// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

namespace ReaderUi {

inline bool reduced_motion = false;

/// Whether things are to be where they go at once: no gliding, turning or fading. Main thread.
[[nodiscard]] inline bool ReducedMotion() {
    return reduced_motion;
}

inline void SetReducedMotion(bool on) {
    reduced_motion = on;
}

/// How far an overlay is shown, 0 to 1, `eased` while it comes or goes.
[[nodiscard]] inline double ShownNow(bool leaving, double eased) {
    return ReducedMotion() ? (leaving ? 0.0 : 1.0) : eased;
}

} // namespace ReaderUi
