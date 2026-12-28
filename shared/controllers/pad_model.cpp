// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "pad_model.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <functional>
#include <thread>

namespace Controllers {

namespace {

constexpr float Distance = 16.5f, HalfView = 0.2309f; ///< The eye's distance; tan of half its height (13 degrees)
constexpr float ShadeAt = 0.44f;                       ///< The least light of the light tone
constexpr Vec3 Lamp{-0.4350f, 0.6023f, 0.6692f};

struct Turn {
    std::array<Vec3, 3> r{}; ///< Rows
    float lift{};
    [[nodiscard]] Vec3 On(const Vec3& v) const {
        return {r[0][0] * v[0] + r[0][1] * v[1] + r[0][2] * v[2], r[1][0] * v[0] + r[1][1] * v[1] + r[1][2] * v[2],
                r[2][0] * v[0] + r[2][1] * v[1] + r[2][2] * v[2]};
    }
    /// The other way: from the picture's frame to the pad's.
    [[nodiscard]] Vec3 Back(const Vec3& v) const {
        return {r[0][0] * v[0] + r[1][0] * v[1] + r[2][0] * v[2], r[0][1] * v[0] + r[1][1] * v[1] + r[2][1] * v[2],
                r[0][2] * v[0] + r[1][2] * v[1] + r[2][2] * v[2]};
    }
};

/// Round x, then y, then z, as the page's matrix has them.
Turn Turned(float x, float y, float z) {
    const float a = std::cos(x), b = std::sin(x), c = std::cos(y), d = std::sin(y), e = std::cos(z), f = std::sin(z);
    return {{Vec3{c * e, -c * f, d}, Vec3{a * f + b * e * d, a * e - b * f * d, -b * c}, Vec3{b * f - a * e * d, b * e + a * f * d, a * c}}, 0};
}

Turn HeldAt(const PadPose& pose) {
    const double t = pose.seconds;
    const float go = pose.still ? 0.0f : 1.0f;
    Turn turn = Turned(pose.lean + go * 0.045f * static_cast<float>(std::sin(t * 0.9 + 1)), pose.yaw + go * 0.07f * static_cast<float>(std::sin(t * 0.7)),
                       go * 0.018f * static_cast<float>(std::sin(t * 0.8 + 2)));
    // Lower while it leans, so that the shoulder buttons stay in the picture.
    turn.lift = go * 0.12f * static_cast<float>(std::sin(t * 1.25)) - (pose.lean - 0.1f) * 0.75f;
    return turn;
}

/// The lamp in the pad's frame. It stays where it is while the pad drifts, and follows it to a chosen
/// button, so that the face stays lit.
Vec3 LampOn(const PadPose& pose, const Turn& turn) {
    return turn.Back(Turned(pose.lean - 0.1f, pose.yaw + 0.16f, 0).On(Lamp));
}

float Smooth(float a, float b, float x) {
    const float t = std::clamp((x - a) / (b - a), 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

float Dot(const Vec3& a, const Vec3& b) {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

Vec3 Unit(const Vec3& v) {
    const float l = std::max(1e-6f, std::sqrt(Dot(v, v)));
    return {v[0] / l, v[1] / l, v[2] / l};
}

/// A value between a grid's cells; `x` and `y` in the pad's units.
template <typename T>
float Between(const std::vector<T>& grid, int w, int h, float step, float x, float y) {
    const float u = std::clamp(x / step + static_cast<float>(w) / 2, 0.0f, static_cast<float>(w) - 1.001f);
    const float v = std::clamp(y / step + static_cast<float>(h) / 2, 0.0f, static_cast<float>(h) - 1.001f);
    const int i = static_cast<int>(u), j = static_cast<int>(v);
    const float a = u - static_cast<float>(i), b = v - static_cast<float>(j);
    const T* at = grid.data() + j * w + i;
    return (static_cast<float>(at[0]) * (1 - a) + static_cast<float>(at[1]) * a) * (1 - b) + (static_cast<float>(at[w]) * (1 - a) + static_cast<float>(at[w + 1]) * a) * b;
}

/// Rows 0 to `rows` shared out among a few threads.
void Share(int rows, const std::function<void(int from, int to)>& work) {
    const int many = std::clamp(static_cast<int>(std::thread::hardware_concurrency()) / 2, 1, 4);
    std::vector<std::thread> others;
    for (int i = 1; i < many; ++i) {
        others.emplace_back(work, rows * i / many, rows * (i + 1) / many);
    }
    work(0, rows / many);
    for (std::thread& other : others) {
        other.join();
    }
}

struct Corner {
    float x, y, w; ///< On the picture's fine grid; w: 1 over the depth
};

} // namespace

int PadModel::PartOf(std::string_view name) const {
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (parts[i].name == name) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

PadModel ReadPadModel(const void* file, std::size_t size, std::string_view pad) {
    PadModel model;
    const auto* const bytes = static_cast<const unsigned char*>(file);
    std::size_t at = 0;
    const auto take = [&](void* to, std::size_t n) {
        if (at + n > size) {
            at = size + 1;
            return false;
        }
        std::memcpy(to, bytes + at, n);
        at += n;
        return true;
    };
    const auto name = [&] {
        char text[13] = {};
        return take(text, 12) ? std::string(text) : std::string();
    };
    char mark[4] = {};
    std::uint32_t head[2] = {};
    if (!take(mark, 4) || std::memcmp(mark, "FPAD", 4) != 0 || !take(head, 8) || head[0] != 1) {
        return model;
    }
    for (std::uint32_t i = 0; i < head[1]; ++i) {
        const std::string id = name();
        std::uint32_t counts[4] = {}; // parts, points, corners, bytes
        if (!take(counts, sizeof counts)) {
            return {};
        }
        if (id != pad) {
            at += counts[3];
            continue;
        }
        constexpr std::size_t Cells = static_cast<std::size_t>(PadModel::W) * PadModel::H;
        const std::size_t want = counts[0] * std::size_t{36} + counts[1] * std::size_t{9} + counts[2] * std::size_t{2} + Cells * 7;
        if (want != counts[3] || at + want > size) {
            return {};
        }
        for (std::uint32_t p = 0; p < counts[0]; ++p) {
            PadPart part;
            part.name = name();
            std::uint32_t three[3] = {};
            std::int16_t box[6] = {};
            take(three, sizeof three);
            take(box, sizeof box);
            part.kind = static_cast<int>(three[0]);
            part.first = three[1];
            part.count = three[2];
            for (std::size_t k = 0; k < 3; ++k) {
                part.lo[k] = static_cast<float>(box[k]) / 3000;
                part.hi[k] = static_cast<float>(box[k + 3]) / 3000;
            }
            part.group = static_cast<int>(p) + 1;
            model.parts.push_back(std::move(part));
        }
        if (const int middle = model.PartOf("cross"); middle >= 0) {
            for (const char* const arm : {"up", "down", "left", "right"}) {
                if (const int k = model.PartOf(arm); k >= 0) {
                    model.parts[static_cast<std::size_t>(k)].group = model.parts[static_cast<std::size_t>(middle)].group;
                }
            }
        }
        std::vector<std::int16_t> places(counts[1] * std::size_t{3});
        std::vector<std::int8_t> faces(counts[1] * std::size_t{3});
        take(places.data(), places.size() * 2);
        take(faces.data(), faces.size());
        for (std::size_t p = 0; p < counts[1]; ++p) {
            model.points.push_back({static_cast<float>(places[p * 3]) / 3000, static_cast<float>(places[p * 3 + 1]) / 3000, static_cast<float>(places[p * 3 + 2]) / 3000});
            model.normals.push_back({static_cast<float>(faces[p * 3]) / 127, static_cast<float>(faces[p * 3 + 1]) / 127, static_cast<float>(faces[p * 3 + 2]) / 127});
        }
        model.corners.resize(counts[2]);
        take(model.corners.data(), model.corners.size() * 2);
        model.slope.resize(Cells * 2);
        model.height.resize(Cells);
        model.rise.resize(Cells * 4);
        take(model.slope.data(), model.slope.size());
        take(model.height.data(), model.height.size());
        take(model.rise.data(), model.rise.size());
        for (const PadPart& part : model.parts) {
            if (part.first + std::size_t{part.count} > model.corners.size()) {
                return {};
            }
        }
        if (std::any_of(model.corners.begin(), model.corners.end(), [&](std::uint16_t c) { return c >= counts[1]; })) {
            return {};
        }
        // The cells that a button's shadow can reach: those within its longest shadow.
        constexpr int Wide = PadModel::W * 2, Tall = PadModel::H * 2, Reach = 36;
        std::vector<std::uint8_t> across(model.rise.size(), 0);
        model.shaded.assign(model.rise.size(), 0);
        for (int y = 0; y < Tall; ++y) {
            for (int x = 0, last = -Reach - 1; x < Wide; ++x) {
                last = model.rise[static_cast<std::size_t>(y * Wide + x)] != 0 ? x : last;
                across[static_cast<std::size_t>(y * Wide + x)] = x - last <= Reach ? 1 : 0;
            }
            for (int x = Wide - 1, last = Wide + Reach; x >= 0; --x) {
                last = model.rise[static_cast<std::size_t>(y * Wide + x)] != 0 ? x : last;
                across[static_cast<std::size_t>(y * Wide + x)] |= last - x <= Reach ? 1 : 0;
            }
        }
        for (int x = 0; x < Wide; ++x) {
            for (int y = 0, last = -Reach - 1; y < Tall; ++y) {
                last = across[static_cast<std::size_t>(y * Wide + x)] != 0 ? y : last;
                model.shaded[static_cast<std::size_t>(y * Wide + x)] = y - last <= Reach ? 1 : 0;
            }
            for (int y = Tall - 1, last = Tall + Reach; y >= 0; --y) {
                last = across[static_cast<std::size_t>(y * Wide + x)] != 0 ? y : last;
                model.shaded[static_cast<std::size_t>(y * Wide + x)] |= last - y <= Reach ? 1 : 0;
            }
        }
        // A clamshell's upper half would hide the rest if it leant further.
        model.lean = model.PartOf("lid") >= 0 ? 0.3f : 0.8f;
        return model;
    }
    return model;
}

void PadPose::Follow(const PadModel& model, std::string_view chosen, double elapsed) {
    const bool shoulder = chosen == "l1" || chosen == "l2" || chosen == "r1" || chosen == "r2";
    const float k = still ? 1.0f : 1.0f - static_cast<float>(std::exp(-elapsed * 6));
    lean += ((shoulder ? model.lean : 0.1f) - lean) * k;
    yaw += ((shoulder ? chosen[0] == 'l' ? 0.22f : -0.22f : -0.16f) - yaw) * k;
    seconds += elapsed;
}

std::uint32_t MixColours(std::uint32_t from, std::uint32_t to, float by) {
    std::uint32_t out = 0;
    for (const int at : {16, 8, 0}) {
        const float a = static_cast<float>(from >> at & 255), b = static_cast<float>(to >> at & 255);
        out |= static_cast<std::uint32_t>(std::lround(std::clamp(a + (b - a) * by, 0.0f, 255.0f))) << at;
    }
    return out;
}

PadPartLook PadTones(std::uint32_t ground, std::uint32_t raised, std::uint32_t ink) {
    const auto light = [](std::uint32_t c) { return 0.3f * static_cast<float>(c >> 16 & 255) + 0.59f * static_cast<float>(c >> 8 & 255) + 0.11f * static_cast<float>(c & 255); };
    PadPartLook look;
    look.line = ink;
    if (light(ground) < light(ink)) {
        // A dark theme: the light tone is the raised colour, brighter, its own hue kept.
        std::uint32_t bright = 0;
        for (const int at : {16, 8, 0}) {
            bright |= std::min<std::uint32_t>(255, (raised >> at & 255) * 8 / 5) << at;
        }
        look.light = MixColours(bright, ink, 0.03f);
        look.dark = MixColours(raised, ink, 0.01f);
    } else {
        look.light = raised;
        look.dark = MixColours(raised, ink, 0.2f);
    }
    return look;
}

void DrawPad(const PadModel& model, const PadPose& pose, const std::vector<PadPartLook>& looks, int width, int height, std::uint32_t* out) {
    std::fill_n(out, static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0u);
    if (model.parts.empty() || looks.size() < model.parts.size() || width < 8 || height < 8) {
        return;
    }
    constexpr int Fine = 2;
    const int fw = width * Fine, fh = height * Fine;
    const Turn turn = HeldAt(pose);
    const Vec3 lamp = LampOn(pose, turn);
    const float scale = static_cast<float>(fh) / 2 / HalfView;

    std::vector<Corner> at(model.points.size());
    for (std::size_t i = 0; i < at.size(); ++i) {
        const Vec3 p = turn.On(model.points[i]);
        const float w = 1 / (Distance - p[2]);
        at[i] = {static_cast<float>(fw) / 2 + p[0] * w * scale, static_cast<float>(fh) / 2 - (p[1] + turn.lift) * w * scale, w};
    }

    // The nearest triangle of each point of the fine grid.
    const std::size_t fine = static_cast<std::size_t>(fw) * static_cast<std::size_t>(fh);
    std::vector<float> depth(fine, 0.0f);
    std::vector<std::uint8_t> id(fine, 0);
    std::vector<std::uint32_t> triangle(fine);
    constexpr float Slack = 0.0005f; // no holes along the edge that two triangles share
    Share(fh, [&](int from, int to) {
        for (std::size_t p = 0; p < model.parts.size(); ++p) {
            const PadPart& part = model.parts[p];
            for (std::uint32_t c = part.first; c + 2 < part.first + part.count; c += 3) {
                const Corner& a = at[model.corners[c]];
                const Corner& b = at[model.corners[c + 1]];
                const Corner& d = at[model.corners[c + 2]];
                const float area = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x);
                if (area > -1e-6f && area < 1e-6f) {
                    continue;
                }
                const int y0 = std::max(from, static_cast<int>(std::ceil(std::min({a.y, b.y, d.y}) - 0.5f)));
                const int y1 = std::min(to - 1, static_cast<int>(std::floor(std::max({a.y, b.y, d.y}) - 0.5f)));
                const int x0 = std::max(0, static_cast<int>(std::ceil(std::min({a.x, b.x, d.x}) - 0.5f)));
                const int x1 = std::min(fw - 1, static_cast<int>(std::floor(std::max({a.x, b.x, d.x}) - 0.5f)));
                const float ux = (d.y - a.y) / area, uy = -(d.x - a.x) / area, vx = -(b.y - a.y) / area, vy = (b.x - a.x) / area;
                const float dw = ux * (b.w - a.w) + vx * (d.w - a.w);
                for (int y = y0; y <= y1; ++y) {
                    const float px = static_cast<float>(x0) + 0.5f - a.x, py = static_cast<float>(y) + 0.5f - a.y;
                    float u = ux * px + uy * py, v = vx * px + vy * py, w = a.w + u * (b.w - a.w) + v * (d.w - a.w);
                    std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(fw) + static_cast<std::size_t>(x0);
                    for (int x = x0; x <= x1; ++x, ++i, u += ux, v += vx, w += dw) {
                        if (u >= -Slack && v >= -Slack && u + v <= 1 + Slack && w > depth[i]) {
                            depth[i] = w;
                            id[i] = static_cast<std::uint8_t>(p + 1);
                            triangle[i] = c;
                        }
                    }
                }
            }
        }
    });

    // The case's light for each cell of its map, and how far each cell is in a button's shadow.
    constexpr int W = PadModel::W, H = PadModel::H;
    std::vector<float> lit(static_cast<std::size_t>(W) * H), shade(static_cast<std::size_t>(W) * H * 4, -1.0f);
    for (std::size_t i = 0; i < lit.size(); ++i) {
        const float x = static_cast<float>(model.slope[i * 2]) / 127, y = static_cast<float>(model.slope[i * 2 + 1]) / 127;
        lit[i] = x * lamp[0] + y * lamp[1] + std::sqrt(std::max(0.0f, 1 - x * x - y * y)) * lamp[2];
    }
    if (lamp[2] > 0.1f) {
        Share(H * 2, [&](int from, int to) {
            constexpr float Rise = 0.07f;
            constexpr float Cell = PadModel::Step / 2;
            const float ax = lamp[0] / lamp[2] * Rise / Cell, ay = lamp[1] / lamp[2] * Rise / Cell;
            for (int y = from; y < to; ++y) {
                for (int x = 0; x < W * 2; ++x) {
                    if (model.shaded[static_cast<std::size_t>(y * W * 2 + x)] == 0) {
                        continue;
                    }
                    const float ground = static_cast<float>(model.height[static_cast<std::size_t>(y / 2 * W + x / 2)]) / 63 + 0.03f;
                    float most = -1;
                    for (int k = 1; k <= 13; ++k) {
                        const float u = static_cast<float>(x) + ax * static_cast<float>(k), v = static_cast<float>(y) + ay * static_cast<float>(k);
                        const int i = static_cast<int>(u), j = static_cast<int>(v);
                        if (u < 0 || v < 0 || i >= W * 2 - 1 || j >= H * 2 - 1) {
                            break;
                        }
                        const std::uint8_t* const cell = model.rise.data() + j * W * 2 + i;
                        if (cell[0] + cell[1] + cell[W * 2] + cell[W * 2 + 1] == 0) {
                            continue;
                        }
                        const float a = u - static_cast<float>(i), b = v - static_cast<float>(j);
                        const float high = ((cell[0] * (1 - a) + cell[1] * a) * (1 - b) + (cell[W * 2] * (1 - a) + cell[W * 2 + 1] * a) * b) / 100;
                        most = std::max(most, high - ground - Rise * static_cast<float>(k));
                    }
                    shade[static_cast<std::size_t>(y * W * 2 + x)] = std::clamp(most, -0.2f, 0.2f);
                }
            }
        });
    }

    // How much light falls on each point of the picture, and how deep in a shadow it is.
    const std::size_t cells = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    std::vector<float> light(cells, 1.0f), shadow(cells, -0.2f);
    Share(height, [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            for (int x = 0; x < width; ++x) {
                const std::size_t f = static_cast<std::size_t>(y * Fine) * static_cast<std::size_t>(fw) + static_cast<std::size_t>(x * Fine);
                if (id[f] == 0) {
                    continue;
                }
                const PadPart& part = model.parts[id[f] - 1u];
                const std::uint32_t c = triangle[f];
                const std::uint16_t ia = model.corners[c], ib = model.corners[c + 1], id_ = model.corners[c + 2];
                const Corner &a = at[ia], &b = at[ib], &d = at[id_];
                const float area = (b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x);
                const float px = static_cast<float>(x * Fine) + 0.5f - a.x, py = static_cast<float>(y * Fine) + 0.5f - a.y;
                float u = (px * (d.y - a.y) - py * (d.x - a.x)) / area, v = (py * (b.x - a.x) - px * (b.y - a.y)) / area;
                const float w = a.w + u * (b.w - a.w) + v * (d.w - a.w);
                u *= b.w / w;
                v *= d.w / w;
                const auto mix = [&](const std::vector<Vec3>& of) {
                    Vec3 r;
                    for (std::size_t k = 0; k < 3; ++k) {
                        r[k] = of[ia][k] * (1 - u - v) + of[ib][k] * u + of[id_][k] * v;
                    }
                    return r;
                };
                const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
                if (part.kind == 3) { // rounded as a whole
                    const Vec3 p = mix(model.points);
                    Vec3 n;
                    for (std::size_t k = 0; k < 3; ++k) {
                        const float half = std::max(0.01f, (part.hi[k] - part.lo[k]) / 2), q = (p[k] - (part.hi[k] + part.lo[k]) / 2) / half;
                        n[k] = q * q * q / half;
                    }
                    light[i] = Dot(Unit(n), lamp);
                    continue;
                }
                const Vec3 n = Unit(mix(model.normals));
                if (part.kind == 2) {
                    light[i] = n[2] > 0.35f ? lamp[2] : Dot(n, lamp);
                } else if (part.kind == 0) {
                    light[i] = Dot(n, lamp);
                } else {
                    const float front = part.kind == 4 ? 1 : std::max(Smooth(0.1f, 0.4f, n[2]), Smooth(-0.3f, -0.1f, n[2]) * (1 - Smooth(0.55f, 0.8f, n[1])));
                    float value = Dot(n, lamp);
                    if (front > 0) {
                        const Vec3 p = mix(model.points);
                        value += (Between(lit, W, H, PadModel::Step, p[0], p[1]) - value) * front;
                        shadow[i] = Between(shade, W * 2, H * 2, PadModel::Step / 2, p[0], p[1]);
                    }
                    light[i] = value;
                }
            }
        }
    });

    // Lines: along every edge between two parts, on the fine grid.
    std::vector<std::uint8_t> line(fine, 0), whose(fine, 0);
    const float thick = static_cast<float>(width) / 400;
    struct Spot {
        int x, y;
        std::uint8_t much;
    };
    const auto spots = [](float radius) {
        std::vector<Spot> made;
        const int r = static_cast<int>(std::ceil(radius + 0.5f));
        for (int y = -r; y <= r; ++y) {
            for (int x = -r; x <= r; ++x) {
                const float much = std::clamp(radius + 0.5f - std::hypot(static_cast<float>(x), static_cast<float>(y)), 0.0f, 1.0f);
                if (much > 0) {
                    made.push_back({x, y, static_cast<std::uint8_t>(std::lround(much * 255))});
                }
            }
        }
        return made;
    };
    const std::vector<Spot> outer = spots(std::max(1.0f, 1.45f * thick)), inner = spots(std::max(0.7f, 1.0f * thick));
    const auto group = [&](std::uint8_t of) { return of == 0 ? 0 : model.parts[of - 1u].group; };
    const auto draw = [&](int x, int y, std::uint8_t a, std::uint8_t b) {
        if (a == b || group(a) == group(b)) {
            return;
        }
        // The case has the line round the whole; between two parts it is the button's, not the case's.
        const std::uint8_t one = a == 0 ? b : b == 0 ? a : std::max(a, b);
        for (const Spot& s : a == 0 || b == 0 ? outer : inner) {
            const int sx = x + s.x, sy = y + s.y;
            if (sx < 0 || sy < 0 || sx >= fw || sy >= fh) {
                continue;
            }
            const std::size_t i = static_cast<std::size_t>(sy) * static_cast<std::size_t>(fw) + static_cast<std::size_t>(sx);
            if (s.much > line[i]) {
                line[i] = s.much;
                whose[i] = one;
            }
        }
    };
    for (int y = 0; y + 1 < fh; ++y) {
        const std::uint8_t* const row = id.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(fw);
        for (int x = 0; x + 1 < fw; ++x) {
            if (row[x] != row[x + 1]) {
                draw(x, y, row[x], row[x + 1]);
            }
            if (row[x] != row[x + fw]) {
                draw(x, y, row[x], row[x + fw]);
            }
        }
    }

    // Two tones with one hard edge, a pixel wide; the lines over them.
    Share(height, [&](int from, int to) {
        for (int y = from; y < to; ++y) {
            for (int x = 0; x < width; ++x) {
                const std::size_t i = static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x);
                const auto edge = [&](const std::vector<float>& of, float middle, float least) {
                    const float here = of[i], right = x + 1 < width ? of[i + 1] : here, under = y + 1 < height ? of[i + static_cast<std::size_t>(width)] : here;
                    const float soft = std::clamp(std::max(std::abs(right - here), std::abs(under - here)) * 0.8f, least, 0.05f);
                    return Smooth(middle - soft, middle + soft, here);
                };
                float tone = -1, red = 0, green = 0, blue = 0, alpha = 0;
                for (int s = 0; s < Fine * Fine; ++s) {
                    const std::size_t f = static_cast<std::size_t>(y * Fine + s / Fine) * static_cast<std::size_t>(fw) + static_cast<std::size_t>(x * Fine + s % Fine);
                    float r = 0, g = 0, b = 0, a = 0;
                    if (id[f] != 0) {
                        if (tone < 0) {
                            tone = edge(light, ShadeAt, 0.004f) * (1 - edge(shadow, 0, 0.002f));
                        }
                        const PadPartLook& look = looks[id[f] - 1u];
                        const auto part = [&](int shift) {
                            const float low = static_cast<float>(look.dark >> shift & 255), high = static_cast<float>(look.light >> shift & 255);
                            return low + (high - low) * tone;
                        };
                        r = part(16);
                        g = part(8);
                        b = part(0);
                        a = 1;
                    }
                    if (line[f] != 0) {
                        const PadPartLook& look = looks[whose[f] - 1u];
                        const float k = static_cast<float>(line[f]) / 255 * look.line_alpha;
                        r += (static_cast<float>(look.line >> 16 & 255) - r) * k;
                        g += (static_cast<float>(look.line >> 8 & 255) - g) * k;
                        b += (static_cast<float>(look.line & 255) - b) * k;
                        a += (1 - a) * k;
                    }
                    red += r;
                    green += g;
                    blue += b;
                    alpha += a;
                }
                constexpr float Part = 1.0f / (Fine * Fine);
                const auto byte = [](float v) { return static_cast<std::uint32_t>(std::lround(std::clamp(v, 0.0f, 255.0f))); };
                out[i] = byte(alpha * Part * 255) << 24 | byte(red * Part) << 16 | byte(green * Part) << 8 | byte(blue * Part);
            }
        }
    });
}

PadMark MarkOn(const PadModel&, const PadPart& part, const PadPose& pose, int width, int height) {
    const Turn turn = HeldAt(pose);
    const bool above = part.kind == 3;
    const Vec3 middle{(part.lo[0] + part.hi[0]) / 2, above ? part.hi[1] : (part.lo[1] + part.hi[1]) / 2, above ? (part.lo[2] + part.hi[2]) / 2 : part.hi[2]};
    const float size = above ? 1.0f : std::min(part.hi[0] - part.lo[0], part.hi[1] - part.lo[1]) / 2;
    const auto shown = [&](const Vec3& of) {
        const Vec3 p = turn.On(of);
        const float k = static_cast<float>(height) / 2 / HalfView / (Distance - p[2]);
        return std::array<float, 2>{static_cast<float>(width) / 2 + p[0] * k, static_cast<float>(height) / 2 - (p[1] + turn.lift) * k};
    };
    Vec3 right = middle, down = middle;
    right[0] += size;
    down[above ? 2 : 1] += above ? size : -size;
    const auto o = shown(middle), x = shown(right), y = shown(down);
    const Vec3 face = turn.On(above ? Vec3{0, 1, 0} : Vec3{0, 0, 1}), seat = turn.On(middle);
    const Vec3 eye = Unit({-seat[0], -seat[1], Distance - seat[2]});
    return {{x[0] - o[0], x[1] - o[1], y[0] - o[0], y[1] - o[1], o[0], o[1]}, std::max(0.0f, Dot(face, eye))};
}

} // namespace Controllers
