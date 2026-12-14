// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_watch.h"

#include <algorithm>
#include <cstdlib>

namespace Ocr {

namespace {
constexpr int Tolerance = 18;
}

Signature Signature::Of(const Picture& picture, float left, float top, float right, float bottom) {
    Signature out;
    out.columns = Columns;
    out.rows = Rows;
    out.cells.assign(static_cast<size_t>(Columns * Rows), 0);
    out.spread.assign(static_cast<size_t>(Columns * Rows), 0);
    if (picture.width <= 0 || picture.height <= 0 || !picture.pixels) {
        return out;
    }
    const int x0 = std::clamp(static_cast<int>(left * static_cast<float>(picture.width)), 0, picture.width - 1);
    const int y0 = std::clamp(static_cast<int>(top * static_cast<float>(picture.height)), 0, picture.height - 1);
    const int x1 = std::clamp(static_cast<int>(right * static_cast<float>(picture.width)), x0 + 1, picture.width);
    const int y1 = std::clamp(static_cast<int>(bottom * static_cast<float>(picture.height)), y0 + 1, picture.height);
    for (int row = 0; row < Rows; ++row) {
        const int from_y = y0 + (y1 - y0) * row / Rows;
        const int to_y = std::min(std::max(from_y + 1, y0 + (y1 - y0) * (row + 1) / Rows), y1);
        for (int column = 0; column < Columns; ++column) {
            const int from_x = x0 + (x1 - x0) * column / Columns;
            const int to_x = std::min(std::max(from_x + 1, x0 + (x1 - x0) * (column + 1) / Columns), x1);
            int64_t sum = 0;
            int count = 0;
            for (int y = from_y; y < to_y; ++y) {
                for (int x = from_x; x < to_x; ++x) {
                    const uint32_t pixel = picture.At(x, y);
                    // Brightness as the eye has it, in whole numbers.
                    sum += (((pixel >> 16) & 0xFF) * 77 + ((pixel >> 8) & 0xFF) * 150 + (pixel & 0xFF) * 29) >> 8;
                    ++count;
                }
            }
            const int mean = count > 0 ? static_cast<int>(sum / count) : 0;
            // Track local contrast (mean absolute deviation from cell mean) so outlined white text
            // on a mid-bright background is still detected when white strokes and black outlines
            // cancel out in the cell mean.
            int64_t dev = 0;
            for (int y = from_y; y < to_y; ++y) {
                for (int x = from_x; x < to_x; ++x) {
                    const uint32_t pixel = picture.At(x, y);
                    const int luma = static_cast<int>((((pixel >> 16) & 0xFF) * 77 + ((pixel >> 8) & 0xFF) * 150 + (pixel & 0xFF) * 29) >> 8);
                    dev += std::abs(luma - mean);
                }
            }
            const int mad2 = count > 0 ? std::clamp(static_cast<int>((dev * 2) / count), 0, 255) : 0;
            const size_t idx = static_cast<size_t>(row * Columns + column);
            out.cells[idx] = static_cast<uint8_t>(mean);
            out.spread[idx] = static_cast<uint8_t>(mad2);
        }
    }
    return out;
}

Signature Signature::Joined(const std::vector<Signature>& parts) {
    if (parts.size() == 1) {
        return parts[0];
    }
    Signature out;
    out.columns = Columns;
    out.rows = 0;
    for (const Signature& part : parts) {
        out.cells.insert(out.cells.end(), part.cells.begin(), part.cells.end());
        out.spread.insert(out.spread.end(), part.spread.begin(), part.spread.end());
        out.rows += part.rows;
    }
    return out;
}

float Signature::ChangedShare(const Signature& other) const {
    if (other.columns != columns || other.rows != rows || other.cells.size() != cells.size() || other.spread.size() != spread.size()) {
        return 1.0f;
    }
    int changed = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (std::abs(static_cast<int>(cells[i]) - static_cast<int>(other.cells[i])) > Tolerance ||
            std::abs(static_cast<int>(spread[i]) - static_cast<int>(other.spread[i])) > Tolerance) {
            ++changed;
        }
    }
    return static_cast<float>(changed) / static_cast<float>(std::max<size_t>(cells.size(), 1));
}

Watch::Verdict Watch::See(const Signature& signature, int64_t now) {
    const bool moved = !has_last || signature.ChangedShare(last) > still_change;
    last = signature;
    has_last = true;
    if (moved) {
        still_since = now;
        if (moving_since < 0) {
            moving_since = now;
        }
    }
    const bool differs = !has_read || signature.ChangedShare(read) > min_change;
    if (!differs) {
        // Back to what was read (a cursor that blinks): nothing new.
        moving_since = -1;
        told_changed = false;
        return Verdict::Wait;
    }
    const bool still = now - still_since >= settle_ms;
    const bool too_long = moving_since >= 0 && now - moving_since >= longest_wait_ms;
    if (still || too_long) {
        read = signature;
        has_read = true;
        moving_since = -1;
        told_changed = false;
        return Verdict::Read;
    }
    if (!told_changed && has_read) {
        told_changed = true;
        return Verdict::Changed;
    }
    return Verdict::Wait;
}

void Watch::Forget() {
    has_read = false;
    has_last = false;
    moving_since = -1;
    told_changed = false;
}

void Watch::MarkRead(const Signature& signature) {
    read = signature;
    has_read = true;
    moving_since = -1;
    told_changed = false;
}

} // namespace Ocr
