// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "text/letter_cut.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace LetterCut {
namespace {

struct Colour {
    float r{};
    float g{};
    float b{};
};
Colour Of(std::uint32_t pixel) {
    return {static_cast<float>((pixel >> 16) & 0xFF), static_cast<float>((pixel >> 8) & 0xFF), static_cast<float>(pixel & 0xFF)};
}
std::uint32_t Byte(float value) {
    return static_cast<std::uint32_t>(std::clamp(value, 0.0F, 255.0F) + 0.5F);
}
std::uint32_t Pixel(const Colour& c, float alpha = 1) {
    return (Byte(alpha * 255) << 24) | (Byte(c.r) << 16) | (Byte(c.g) << 8) | Byte(c.b);
}
Colour operator-(const Colour& a, const Colour& b) { return {a.r - b.r, a.g - b.g, a.b - b.b}; }
float Dot(const Colour& a, const Colour& b) { return a.r * b.r + a.g * b.g + a.b * b.b; }
float Size(const Colour& a) { return std::sqrt(Dot(a, a)); }

Colour Median(std::vector<Colour>& colours) {
    if (colours.empty()) {
        return {};
    }
    const auto middle = static_cast<std::ptrdiff_t>(colours.size() / 2);
    Colour out;
    for (float Colour::* channel : {&Colour::r, &Colour::g, &Colour::b}) {
        std::nth_element(colours.begin(), colours.begin() + middle, colours.end(),
                         [channel](const Colour& a, const Colour& b) { return a.*channel < b.*channel; });
        out.*channel = colours[static_cast<std::size_t>(middle)].*channel;
    }
    return out;
}

Area Within(const Area& area, int grow_x, int grow_y, int width, int height) {
    const int left = std::clamp(area.x - grow_x, 0, width);
    const int top = std::clamp(area.y - grow_y, 0, height);
    const int right = std::clamp(area.x + area.width + grow_x, left, width);
    const int bottom = std::clamp(area.y + area.height + grow_y, top, height);
    return {left, top, right - left, bottom - top};
}

/// What is behind the masked pixels, from those around them: averages of the pixels that are known,
/// at half the size again and again, and back up into the holes.
struct Level {
    int width{};
    int height{};
    std::vector<Colour> colours;
    std::vector<float> weights;
};
void Fill(std::vector<Colour>& colours, const std::vector<std::uint8_t>& hole, int width, int height) {
    std::vector<Level> levels(1);
    levels[0].width = width;
    levels[0].height = height;
    levels[0].colours = colours;
    levels[0].weights.resize(hole.size());
    for (std::size_t i = 0; i < hole.size(); ++i) {
        levels[0].weights[i] = hole[i] != 0 ? 0.0F : 1.0F;
    }
    while (levels.back().width > 2 && levels.back().height > 2 && levels.size() < 9) {
        const Level& from = levels.back();
        Level half;
        half.width = (from.width + 1) / 2;
        half.height = (from.height + 1) / 2;
        const auto size = static_cast<std::size_t>(half.width) * static_cast<std::size_t>(half.height);
        half.colours.resize(size);
        half.weights.resize(size);
        for (int y = 0; y < half.height; ++y) {
            for (int x = 0; x < half.width; ++x) {
                Colour sum;
                float weight = 0;
                for (int dy = 0; dy < 2; ++dy) {
                    for (int dx = 0; dx < 2; ++dx) {
                        const int fx = std::min(from.width - 1, 2 * x + dx);
                        const int fy = std::min(from.height - 1, 2 * y + dy);
                        const auto at = static_cast<std::size_t>(fy) * static_cast<std::size_t>(from.width) + static_cast<std::size_t>(fx);
                        const float w = from.weights[at];
                        sum.r += from.colours[at].r * w;
                        sum.g += from.colours[at].g * w;
                        sum.b += from.colours[at].b * w;
                        weight += w;
                    }
                }
                const auto to = static_cast<std::size_t>(y) * static_cast<std::size_t>(half.width) + static_cast<std::size_t>(x);
                if (weight > 0) {
                    half.colours[to] = {sum.r / weight, sum.g / weight, sum.b / weight};
                }
                half.weights[to] = std::min(1.0F, weight);
            }
        }
        levels.push_back(std::move(half));
    }
    for (std::size_t l = levels.size() - 1; l-- > 0;) {
        const Level& half = levels[l + 1];
        Level& full = levels[l];
        for (int y = 0; y < full.height; ++y) {
            for (int x = 0; x < full.width; ++x) {
                const auto at = static_cast<std::size_t>(y) * static_cast<std::size_t>(full.width) + static_cast<std::size_t>(x);
                const float known = full.weights[at];
                if (known >= 1) {
                    continue;
                }
                const float fx = std::clamp((static_cast<float>(x) - 0.5F) / 2, 0.0F, static_cast<float>(half.width - 1));
                const float fy = std::clamp((static_cast<float>(y) - 0.5F) / 2, 0.0F, static_cast<float>(half.height - 1));
                const int x0 = static_cast<int>(fx);
                const int y0 = static_cast<int>(fy);
                const int x1 = std::min(half.width - 1, x0 + 1);
                const int y1 = std::min(half.height - 1, y0 + 1);
                const float ax = fx - static_cast<float>(x0);
                const float ay = fy - static_cast<float>(y0);
                const auto pick = [&half](int px, int py) -> const Colour& {
                    return half.colours[static_cast<std::size_t>(py) * static_cast<std::size_t>(half.width) + static_cast<std::size_t>(px)];
                };
                const auto mix = [&](float Colour::* c) {
                    const float top = pick(x0, y0).*c * (1 - ax) + pick(x1, y0).*c * ax;
                    const float bottom = pick(x0, y1).*c * (1 - ax) + pick(x1, y1).*c * ax;
                    return top * (1 - ay) + bottom * ay;
                };
                Colour& to = full.colours[at];
                to = {to.r * known + mix(&Colour::r) * (1 - known), to.g * known + mix(&Colour::g) * (1 - known),
                      to.b * known + mix(&Colour::b) * (1 - known)};
                full.weights[at] = 1;
            }
        }
    }
    colours = std::move(levels[0].colours);
}

/// How far a box goes before its frame: from the letters outwards, to where a line of its picture
/// differs from the one before it along most of its length.
Area FindInside(const std::vector<Colour>& ground, int width, int height, const Area& rows, const Area& box, int tall, Area& with_frame) {
    const auto at = [&](int x, int y) -> const Colour& {
        return ground[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    };
    const Area limits = Within(box, 0, 0, width, height);
    constexpr int Places = 48;
    // Whether the line at `to` has one colour of its own.
    const auto plain = [&](bool level, int to) {
        const int first = level ? rows.x : rows.y;
        const int length = level ? rows.width : rows.height;
        std::vector<Colour> colours;
        colours.reserve(Places);
        for (int i = 0; i < Places; ++i) {
            const int along = first + (2 * i + 1) * length / (2 * Places);
            colours.push_back(level ? at(along, to) : at(to, along));
        }
        std::vector<Colour> sorted = colours;
        const Colour middle = Median(sorted);
        const auto same = std::count_if(colours.begin(), colours.end(), [&middle](const Colour& c) { return Size(c - middle) < 34; });
        return same * 10 >= Places * 8;
    };
    // Whether it also differs from that at `from` at most of the places along it: an edge in the scene
    // behind a see-through box has not one colour.
    const auto framed = [&](bool level, int from, int to) {
        const int first = level ? rows.x : rows.y;
        const int length = level ? rows.width : rows.height;
        int differs = 0;
        for (int i = 0; i < Places; ++i) {
            const int along = first + (2 * i + 1) * length / (2 * Places);
            const Colour change = level ? at(along, to) - at(along, from) : at(to, along) - at(from, along);
            differs += Size(change) > 34 ? 1 : 0;
        }
        return differs * 10 >= Places * 8 && plain(level, to);
    };
    constexpr int Step = 3; // a frame drawn larger than the console did has soft edges
    int top = rows.y;
    while (top > limits.y && !(top - Step >= 0 && framed(true, top, top - Step))) {
        --top;
    }
    int bottom = rows.y + rows.height - 1;
    while (bottom < limits.y + limits.height - 1 && !(bottom + Step < height && framed(true, bottom, bottom + Step))) {
        ++bottom;
    }
    int left = rows.x;
    while (left > limits.x && !(left - Step >= 0 && framed(false, left, left - Step))) {
        --left;
    }
    int right = rows.x + rows.width - 1;
    while (right < limits.x + limits.width - 1 && !(right + Step < width && framed(false, right, right + Step))) {
        ++right;
    }
    // The frame goes on for as long as it has one colour all along, and no further than a part of a
    // letter's height: a dark scene above the box has one colour too.
    const int most = std::max(2 * Step, tall / 5);
    int above = top - Step >= 0 && framed(true, top, top - Step) ? top - Step : top;
    while (above < top && above > 0 && top - above < most && plain(true, above - 1)) {
        --above;
    }
    int below = bottom + Step < height && framed(true, bottom, bottom + Step) ? bottom + Step : bottom;
    while (below > bottom && below + 1 < height && below - bottom < most && plain(true, below + 1)) {
        ++below;
    }
    with_frame = {left, above, right - left + 1, below - above + 1};
    return {left, top, right - left + 1, bottom - top + 1};
}

/// How far the letters stand beside their cells, all of them alike: the step to the side (or down) at
/// which the cells' two edges go through the least of any letter, in the middle where several are as good.
int Beside(const std::vector<std::uint32_t>& letters, int width, int height, const std::vector<Area>& cells, bool sideways, int reach) {
    const auto alpha = [&](int x, int y) {
        return x < 0 || y < 0 || x >= width || y >= height
                   ? 0
                   : static_cast<int>(letters[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] >> 24);
    };
    std::vector<long> costs;
    for (int by = -reach; by <= reach; ++by) {
        long cost = 0;
        for (const Area& cell : cells) {
            const int length = sideways ? cell.height : cell.width;
            for (int k = 0; k < length; ++k) {
                cost += sideways ? alpha(cell.x + by, cell.y + k) + alpha(cell.x + cell.width - 1 + by, cell.y + k)
                                 : alpha(cell.x + k, cell.y + by) + alpha(cell.x + k, cell.y + cell.height - 1 + by);
            }
        }
        costs.push_back(cost);
    }
    const auto [least, most] = std::minmax_element(costs.begin(), costs.end());
    const long enough = *least + (*most - *least) / 16;
    const int count = static_cast<int>(costs.size());
    int from = static_cast<int>(least - costs.begin());
    int to = from;
    while (from > 0 && costs[static_cast<std::size_t>(from - 1)] <= enough) {
        --from;
    }
    while (to + 1 < count && costs[static_cast<std::size_t>(to + 1)] <= enough) {
        ++to;
    }
    return (from + to) / 2 - reach;
}

/// The cells as places in `letters` (Cut::places).
std::vector<Area> Places(const std::vector<std::uint32_t>& letters, int width, int height, const std::vector<Area>& cells) {
    const auto alpha = [&](int x, int y) {
        return static_cast<int>(letters[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] >> 24);
    };
    // The line across `strip` between `from` and `to` that goes through the least of any letter; of two as
    // empty, the one nearer to `wanted`. `upright`: a column of pixels.
    const auto seam = [&](const Area& strip, bool upright, int from, int to, int wanted) {
        const int limit = upright ? width : height;
        from = std::clamp(from, 0, limit - 1);
        to = std::clamp(to, from, limit - 1);
        int best = std::clamp(wanted, from, to);
        int least = -1;
        for (int line = from; line <= to; ++line) {
            int cut = std::abs(line - wanted) * 6;
            for (int k = 0; k < (upright ? strip.height : strip.width); ++k) {
                cut += upright ? alpha(line, strip.y + k) : alpha(strip.x + k, line);
            }
            if (least < 0 || cut < least) {
                least = cut;
                best = line;
            }
        }
        return best;
    };
    std::vector<Area> out;
    out.reserve(cells.size());
    for (std::size_t first = 0; first < cells.size();) {
        // One row (or column) of them.
        const auto follows = [&](std::size_t i, bool upright) {
            const Area& a = cells[i];
            const Area& b = cells[i + 1];
            const int size = std::max(1, std::min(a.width, a.height));
            return upright ? b.x > a.x && std::abs((b.y + b.height / 2) - (a.y + a.height / 2)) < size / 2
                           : b.y > a.y && std::abs((b.x + b.width / 2) - (a.x + a.width / 2)) < size / 2;
        };
        const bool upright = first + 1 >= cells.size() || !follows(first, false);
        std::size_t last = first;
        Area row = cells[first];
        while (last + 1 < cells.size() && follows(last, upright)) {
            const Area& next = cells[++last];
            const int right = std::max(row.x + row.width, next.x + next.width);
            const int bottom = std::max(row.y + row.height, next.y + next.height);
            row.x = std::min(row.x, next.x);
            row.y = std::min(row.y, next.y);
            row.width = right - row.x;
            row.height = bottom - row.y;
        }
        row = Within(row, 0, 0, width, height);
        const int reach = std::max(2, std::min(cells[first].width, cells[first].height) / 5);
        // Its edge above and below (beside a column), then those between its letters.
        const int near = upright ? row.y : row.x;
        const int far = near + (upright ? row.height : row.width);
        const int before = seam(row, !upright, near - reach, near + reach / 2, near);
        const int after = seam(row, !upright, far - reach / 2, far + reach, far);
        int from = 0;
        for (std::size_t i = first; i <= last; ++i) {
            const Area& cell = cells[i];
            const int start = upright ? cell.x : cell.y;
            const int end = start + (upright ? cell.width : cell.height);
            from = i == first ? start - reach : from;
            int until = end + reach;
            int next = until;
            if (i < last) {
                const int other = upright ? cells[i + 1].x : cells[i + 1].y;
                const int at = seam(row, upright, std::min(end, other) - reach, std::max(end, other) + reach, (end + other) / 2);
                until = std::min(at, end + reach);
                next = std::max(at, other - reach);
            }
            const Area place = upright ? Area{from, before, until - from, after - before} : Area{before, from, after - before, until - from};
            out.push_back(Within(place, 0, 0, width, height));
            from = next;
        }
        first = last + 1;
    }
    return out;
}

} // namespace

Cut Take(const std::uint32_t* pixels, int width, int height, int stride, const std::vector<Area>& cells,
         const std::vector<Area>& erase, const Area& box) {
    Cut cut;
    cut.inside = Within(box, 0, 0, width, height);
    cut.framed = cut.inside;
    if (pixels == nullptr || width < 8 || height < 8 || cells.empty()) {
        return cut;
    }
    const auto total = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    const auto index = [width](int x, int y) {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
    };
    std::vector<Colour> picture(total);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            picture[index(x, y)] = Of(pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) + static_cast<std::size_t>(x)]);
        }
    }
    std::vector<int> heights;
    Area rows = Within(cells.front(), 0, 0, width, height);
    for (const Area& cell : cells) {
        const Area part = Within(cell, 0, 0, width, height);
        const int right = std::max(rows.x + rows.width, part.x + part.width);
        const int bottom = std::max(rows.y + rows.height, part.y + part.height);
        rows.x = std::min(rows.x, part.x);
        rows.y = std::min(rows.y, part.y);
        rows.width = right - rows.x;
        rows.height = bottom - rows.y;
        heights.push_back(cell.height);
    }
    std::nth_element(heights.begin(), heights.begin() + static_cast<std::ptrdiff_t>(heights.size() / 2), heights.end());
    const int tall = std::max(1, heights[heights.size() / 2]);
    // Letters stand a little beside the cells a game's script gives for them.
    const int pad_x = std::max(1, tall / 4);
    const int pad_y = std::max(1, tall / 6);

    // 1: a letter's cell, 2: a place to be cleared, 0: the box around them.
    std::vector<std::uint8_t> kind(total, 0);
    const auto mark = [&](const Area& area, int grow_x, int grow_y, std::uint8_t as) {
        const Area part = Within(area, grow_x, grow_y, width, height);
        for (int y = part.y; y < part.y + part.height; ++y) {
            for (int x = part.x; x < part.x + part.width; ++x) {
                kind[index(x, y)] = kind[index(x, y)] == 1 ? 1 : as;
            }
        }
    };
    for (const Area& cell : cells) {
        mark(cell, pad_x, pad_y, 1);
    }
    for (const Area& place : erase) {
        mark(place, 0, 0, 2);
    }

    // What the box looks like beside the letters: between the rows, and around them.
    std::vector<Colour> around;
    Area near = Within(rows, tall, tall / 2, width, height);
    {
        const Area in = cut.inside;
        const int right = std::min(near.x + near.width, in.x + in.width);
        const int bottom = std::min(near.y + near.height, in.y + in.height);
        near.x = std::max(near.x, in.x);
        near.y = std::max(near.y, in.y);
        near.width = std::max(0, right - near.x);
        near.height = std::max(0, bottom - near.y);
    }
    for (int y = near.y; y < near.y + near.height; ++y) {
        for (int x = near.x; x < near.x + near.width; ++x) {
            if (kind[index(x, y)] == 0) {
                around.push_back(picture[index(x, y)]);
            }
        }
    }
    if (around.size() < 32) {
        return cut;
    }
    const std::vector<Colour> beside = around;
    const Colour ground = Median(around);
    cut.average = Pixel(ground);

    // The letters' colour: that of the pixels in their cells that differ most from it.
    std::vector<std::pair<float, Colour>> inked;
    for (const Area& cell : cells) {
        const Area part = Within(cell, 0, 0, width, height);
        for (int y = part.y; y < part.y + part.height; ++y) {
            for (int x = part.x; x < part.x + part.width; ++x) {
                const Colour& c = picture[index(x, y)];
                inked.emplace_back(Size(c - ground), c);
            }
        }
    }
    if (inked.size() < 32) {
        return cut;
    }
    const auto most = static_cast<std::ptrdiff_t>(std::max<std::size_t>(8, inked.size() / 14));
    std::nth_element(inked.begin(), inked.begin() + most, inked.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
    std::vector<Colour> strongest;
    for (std::ptrdiff_t i = 0; i < most; ++i) {
        strongest.push_back(inked[static_cast<std::size_t>(i)].second);
    }
    const Colour ink = Median(strongest);
    cut.ink = Pixel(ink);
    const Colour way = ink - ground;
    const float contrast = Size(way);
    if (contrast < 95) {
        return cut;
    }
    const auto toward = [&](const Colour& c) { return Dot(c - ground, way) / (contrast * contrast); };

    // Too much around the letters looks like a letter: they cannot be told apart.
    const auto alike = std::count_if(beside.begin(), beside.end(), [&](const Colour& c) { return toward(c) > 0.62F; });
    if (static_cast<std::size_t>(alike) * 100 > beside.size() * 4) {
        return cut;
    }

    // Which pixels have some letter in them.
    std::vector<std::uint8_t> hole(total, 0);
    std::size_t strokes = 0;
    std::size_t in_cells = 0;
    std::vector<float> levels;
    for (const Area& cell : cells) {
        const Area part = Within(cell, pad_x, pad_y, width, height);
        levels.clear();
        for (int y = part.y; y < part.y + part.height; ++y) {
            for (int x = part.x; x < part.x + part.width; ++x) {
                levels.push_back(toward(picture[index(x, y)]));
            }
        }
        if (levels.empty()) {
            continue;
        }
        // What is behind this letter is lighter or darker than the box is on average.
        const auto low = levels.begin() + static_cast<std::ptrdiff_t>(levels.size() * 2 / 5);
        std::nth_element(levels.begin(), low, levels.end());
        const float base = std::clamp(*low, -0.4F, 0.5F);
        const float from = base + (1 - base) * 0.3F;
        for (int y = part.y; y < part.y + part.height; ++y) {
            for (int x = part.x; x < part.x + part.width; ++x) {
                if (toward(picture[index(x, y)]) > from) {
                    strokes += hole[index(x, y)] == 0 ? 1 : 0;
                    hole[index(x, y)] = 1;
                }
            }
        }
        in_cells += static_cast<std::size_t>(cell.width) * static_cast<std::size_t>(cell.height);
    }
    if (strokes * 100 < in_cells * 2 || strokes * 100 > in_cells * 62) {
        return cut;
    }
    // A stroke is as light as the letters are, or right beside where it is: what is only half as light is
    // something in the scene behind a see-through box.
    {
        const int close = std::max(2, tall / 10);
        std::vector<int> away(total, close + 1);
        for (std::size_t i = 0; i < total; ++i) {
            away[i] = hole[i] != 0 && toward(picture[i]) > 0.62F ? 0 : close + 1;
        }
        const auto step = [&](int x, int y, int from_x, int from_y) {
            if (from_x >= 0 && from_x < width && from_y >= 0 && from_y < height) {
                away[index(x, y)] = std::min(away[index(x, y)], away[index(from_x, from_y)] + 1);
            }
        };
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                step(x, y, x - 1, y);
                step(x, y, x, y - 1);
            }
        }
        for (int y = height - 1; y >= 0; --y) {
            for (int x = width - 1; x >= 0; --x) {
                step(x, y, x + 1, y);
                step(x, y, x, y + 1);
            }
        }
        for (std::size_t i = 0; i < total; ++i) {
            hole[i] = away[i] > close ? 0 : hole[i];
        }
    }
    // Something light of the scene that comes in from beside the text is no letter: it goes on out of the
    // letters' surroundings, and most of it is outside their cells.
    {
        std::vector<std::uint8_t> core(total, 0);
        for (const Area& cell : cells) {
            const Area part = Within(cell, tall / 12, tall / 12, width, height);
            for (int y = part.y; y < part.y + part.height; ++y) {
                std::fill_n(core.begin() + static_cast<std::ptrdiff_t>(index(part.x, y)), part.width, std::uint8_t{1});
            }
        }
        std::vector<std::uint8_t> seen(total, 0);
        std::vector<std::size_t> piece;
        for (std::size_t start = 0; start < total; ++start) {
            if (hole[start] == 0 || seen[start] != 0) {
                continue;
            }
            piece.assign(1, start);
            seen[start] = 1;
            std::size_t inside = 0;
            bool goes_on = false;
            for (std::size_t next = 0; next < piece.size(); ++next) {
                const int x = static_cast<int>(piece[next] % static_cast<std::size_t>(width));
                const int y = static_cast<int>(piece[next] / static_cast<std::size_t>(width));
                inside += core[piece[next]];
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (x + dx < 0 || y + dy < 0 || x + dx >= width || y + dy >= height) {
                            continue;
                        }
                        const std::size_t at = index(x + dx, y + dy);
                        if (kind[at] != 1) {
                            goes_on = goes_on || toward(picture[at]) > 0.25F;
                        } else if (hole[at] != 0 && seen[at] == 0) {
                            seen[at] = 1;
                            piece.push_back(at);
                        }
                    }
                }
            }
            if (goes_on && inside * 10 < piece.size() * 6) {
                for (const std::size_t at : piece) {
                    hole[at] = 0;
                }
            }
        }
    }
    // Their soft edges and a thin outline or shadow.
    const int soft = std::max(1, static_cast<int>(std::lround(static_cast<float>(tall) / 13)));
    std::vector<std::uint8_t> wide = hole;
    for (int pass = 0; pass < soft; ++pass) {
        std::vector<std::uint8_t> next = wide;
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                if (wide[index(x, y)] != 0 || kind[index(x, y)] != 1) {
                    continue;
                }
                const bool beside_one = (x > 0 && wide[index(x - 1, y)] != 0) || (x + 1 < width && wide[index(x + 1, y)] != 0) ||
                                        (y > 0 && wide[index(x, y - 1)] != 0) || (y + 1 < height && wide[index(x, y + 1)] != 0);
                next[index(x, y)] = beside_one ? 1 : 0;
            }
        }
        wide = std::move(next);
    }
    hole = wide;
    for (std::size_t i = 0; i < total; ++i) {
        hole[i] = kind[i] == 2 ? 1 : hole[i];
    }

    std::vector<Colour> behind = picture;
    Fill(behind, hole, width, height);

    cut.ground.resize(total);
    cut.letters.assign(total, 0);
    for (std::size_t i = 0; i < total; ++i) {
        cut.ground[i] = Pixel(behind[i]);
        if (hole[i] == 0 || kind[i] != 1) {
            continue;
        }
        // The pixel is so much of the letter over what is behind it. Drawn over `behind` at its old
        // place it gives the game's own pixel again.
        const Colour own = ink - behind[i];
        const float reach = std::max(40.0F, Size(own));
        const Colour change = picture[i] - behind[i];
        float alpha = Dot(change, own) / (reach * reach);
        // At least as much as it takes to get from what is behind to the pixel: a dark outline too.
        for (float Colour::* channel : {&Colour::r, &Colour::g, &Colour::b}) {
            const float by = change.*channel;
            const float room = by > 0 ? 255 - behind[i].*channel : behind[i].*channel;
            alpha = std::max(alpha, room > 0 ? std::abs(by) / room : 0.0F);
        }
        alpha = std::min(alpha, 1.0F);
        // A little of it is the scene behind, guessed wrong: it is not to travel with the letter.
        constexpr float Faint = 0.1F;
        if (alpha < Faint) {
            continue;
        }
        const float top = alpha * 255;
        const Colour premultiplied{std::clamp(picture[i].r - (1 - alpha) * behind[i].r, 0.0F, top),
                                   std::clamp(picture[i].g - (1 - alpha) * behind[i].g, 0.0F, top),
                                   std::clamp(picture[i].b - (1 - alpha) * behind[i].b, 0.0F, top)};
        cut.letters[i] = Pixel(premultiplied, alpha);
    }
    cut.aside_x = Beside(cut.letters, width, height, cells, true, pad_x);
    cut.aside_y = Beside(cut.letters, width, height, cells, false, pad_y);
    std::vector<Area> stand = cells;
    for (Area& cell : stand) {
        cell.x += cut.aside_x;
        cell.y += cut.aside_y;
    }
    cut.places = Places(cut.letters, width, height, stand);
    for (std::size_t i = 0; i < cut.places.size(); ++i) {
        const Area& place = cut.places[i];
        for (int y = place.y; y < place.y + place.height && cut.written <= i; ++y) {
            for (int x = place.x; x < place.x + place.width; ++x) {
                if (cut.letters[index(x, y)] >> 24 > 110) {
                    cut.written = i + 1;
                    break;
                }
            }
        }
    }
    cut.inside = FindInside(behind, width, height, rows, box, tall, cut.framed);
    cut.clean = true;
    return cut;
}

} // namespace LetterCut
