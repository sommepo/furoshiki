// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "reader/core/skip_read.h"

namespace Reader {

namespace {
/// A line reported this soon after a press was reported as it began.
constexpr u64 AtOnceFrames = 8;
} // namespace

void SkipRead::Begin(u64 frame, const Seen& seen) {
    *this = SkipRead{};
    running = true;
    choices_at_start = seen.choices;
    texts_at_start = seen.texts;
    last_texts = seen.texts;
    last_text_frame = frame;
    was_up = seen.up;
    held_until = frame;
    next_press = seen.up ? frame : frame + BlindFrames;
}

SkipRead::Step SkipRead::OnFrame(u64 frame, const Seen& seen, bool user_input) {
    Step step;
    if (!running) {
        return step;
    }
    passed = seen.texts - texts_at_start;
    const bool new_text = seen.texts != last_texts;
    if (was_up && !seen.up) {
        tells = tells == Tells::Late ? tells : Tells::AtOnce;
    } else if (was_up && new_text && presses > 0) {
        tells = tells == Tells::Late || frame - pressed_at > AtOnceFrames ? Tells::Late : Tells::AtOnce;
    }
    if (new_text) {
        last_texts = seen.texts;
        last_text_frame = frame;
        presses = 0;
        next_press = frame;
    }
    if (was_up && !seen.up) {
        next_press = frame + BlindFrames;
    }
    if (new_text || !seen.up) {
        // The press has done its work: not a frame longer, or it reaches the next line.
        held_until = was_up || new_text ? frame : held_until;
    }
    was_up = seen.up;

    if (seen.unread != 0) {
        new_since = new_since.value_or(frame);
        if (seen.placed || frame - *new_since >= PlaceFrames) {
            step.end = End::NewLine;
        }
    }
    if (!step.end) {
        if (seen.choices != choices_at_start) {
            step.end = End::Choice;
        } else if (user_input) {
            step.end = new_since ? End::NewLine : End::UserInput;
        } else if (frame - last_text_frame >= NoTextFrames) {
            step.end = End::NoText;
        }
    }
    if (step.end) {
        running = false;
        return step;
    }
    if (new_since) {
        return step; // the button stays up while the line's place is waited for
    }
    if (frame >= next_press) {
        held_until = frame + HeldFrames;
        ++presses;
        pressed_at = frame;
        next_press = frame + (!seen.up || tells != Tells::AtOnce ? BlindFrames : presses == 1 ? AgainFrames : AgainLaterFrames);
    }
    step.press = frame < held_until;
    return step;
}

void SkipRead::Cancel() {
    running = false;
}

} // namespace Reader
