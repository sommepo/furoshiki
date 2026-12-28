// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "ocr_watch.h"

#include <algorithm>
#include <cstdlib>

namespace Ocr {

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

float Signature::ChangedShare(const Signature& other, const Restless* but) const {
    if (other.columns != columns || other.rows != rows || other.cells.size() != cells.size() || other.spread.size() != spread.size()) {
        return 1.0f;
    }
    int changed = 0;
    for (size_t i = 0; i < cells.size(); ++i) {
        if (but && but->Skips(i)) {
            continue;
        }
        if (std::abs(static_cast<int>(cells[i]) - static_cast<int>(other.cells[i])) > Tolerance ||
            std::abs(static_cast<int>(spread[i]) - static_cast<int>(other.spread[i])) > Tolerance) {
            ++changed;
        }
    }
    return static_cast<float>(changed) / static_cast<float>(std::max<size_t>(cells.size(), 1));
}

void Restless::See(const std::vector<uint8_t>& cells, const std::vector<uint8_t>& spread, int columns_, int64_t now) {
    if (all.size() != cells.size() || columns != columns_) {
        columns = columns_;
        all.assign(cells.size(), {});
        for (size_t i = 0; i < cells.size(); ++i) {
            all[i].level.value = cells[i];
            all[i].contrast.value = i < spread.size() ? spread[i] : uint8_t{0};
        }
        seen_at = now;
        Mark();
        return;
    }
    const int64_t passed = std::clamp<int64_t>(now - seen_at, 0, StepMs);
    seen_at = now;
    const auto often = [now](const Track& track) { return track.turned == 3 && now - track.turns[0] <= WindowMs; };
    for (size_t i = 0; i < cells.size(); ++i) {
        Cell& cell = all[i];
        bool changed = Follow(cell.level, cells[i], now);
        if (i < spread.size()) {
            changed = Follow(cell.contrast, spread[i], now) || changed;
        }
        cell.quiet = changed ? 0 : cell.quiet + passed;
        if (changed && (often(cell.level) || often(cell.contrast))) {
            cell.restless = true;
        } else if (cell.restless && cell.quiet >= QuietMs) {
            cell.restless = false;
            cell.level.turned = cell.contrast.turned = 0;
        }
    }
    Mark();
}

bool Restless::Follow(Track& track, uint8_t value, int64_t now) const {
    const int by = static_cast<int>(value) - static_cast<int>(track.value);
    if (std::abs(by) <= tolerance) {
        return false;
    }
    const int8_t way = by > 0 ? int8_t{1} : int8_t{-1};
    if (track.way != 0 && track.way != way) {
        track.turns = {track.turns[1], track.turns[2], now};
        track.turned = std::min(track.turned + 1, 3);
    }
    track.way = way;
    track.value = value;
    return true;
}

void Restless::Rested() {
    for (Cell& cell : all) {
        if (!cell.restless) {
            cell.level.turned = cell.contrast.turned = 0;
        }
    }
}

void Restless::Moved(int64_t now) {
    for (Cell& cell : all) {
        if (cell.restless && now - std::max(cell.level.turns[2], cell.contrast.turns[2]) >= QuietMs) {
            cell.restless = false;
            cell.level.turned = cell.contrast.turned = 0;
        }
    }
    Mark();
}

void Restless::Mark() {
    skipped.assign(all.size(), false);
    const auto count = std::count_if(all.begin(), all.end(), [](const Cell& cell) { return cell.restless; });
    if (count == 0 || count > most || columns <= 0) {
        return;
    }
    const int rows = static_cast<int>(all.size()) / columns;
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            if (!all[static_cast<size_t>(row * columns + column)].restless) {
                continue;
            }
            for (int y = std::max(0, row - 1); y <= std::min(rows - 1, row + 1); ++y) {
                for (int x = std::max(0, column - 1); x <= std::min(columns - 1, column + 1); ++x) {
                    skipped[static_cast<size_t>(y * columns + x)] = true;
                }
            }
        }
    }
}

Watch::Verdict Watch::See(Signature signature, int64_t now, const std::vector<bool>& hidden) {
    if (const Signature& was = has_read ? read : last; (has_read || has_last) && was.cells.size() == signature.cells.size()) {
        for (size_t i = 0; i < std::min(hidden.size(), signature.cells.size()); ++i) {
            if (hidden[i]) {
                signature.cells[i] = was.cells[i];
                signature.spread[i] = was.spread[i];
            }
        }
    }
    restless.See(signature.cells, signature.spread, signature.columns, now);
    const bool moved = !has_last || signature.ChangedShare(last, &restless) > still_change;
    last = signature;
    has_last = true;
    if (moved) {
        still_since = now;
        if (moving_since < 0) {
            moving_since = now;
        }
        restless.Moved(now);
    } else if (now - still_since >= settle_ms) {
        restless.Rested();
    }
    const bool differs = !has_read || signature.ChangedShare(read, &restless) > min_change;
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
    if (early_ms > 0 && now - still_since >= early_ms && early_for != still_since) {
        early_for = still_since;
        return Verdict::Early;
    }
    return Verdict::Wait;
}

bool Watch::StillThere(const Signature& now, const std::vector<bool>& text) const {
    if (!has_read || now.cells.size() != read.cells.size() || text.size() != read.cells.size() || now.spread.size() != read.spread.size()) {
        return false;
    }
    int all = 0, changed = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (!text[i]) {
            continue;
        }
        ++all;
        if (std::abs(static_cast<int>(now.cells[i]) - static_cast<int>(read.cells[i])) > Signature::Tolerance ||
            std::abs(static_cast<int>(now.spread[i]) - static_cast<int>(read.spread[i])) > Signature::Tolerance) {
            ++changed;
        }
    }
    return all > 0 && changed * 3 <= all;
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
