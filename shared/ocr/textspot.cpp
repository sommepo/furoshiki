// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "textspot.h"

#include <algorithm>
#include <cstdlib>
#include <numeric>
#include <tuple>

#include "ort_runtime.h"
#include "vocr_reader.h"

namespace Ocr {

namespace {

// The decode's constants (vocr_onnx.py): at most 64 boxes, a box padded by 18% of its size across
// (at least 2 pixels), at least 4 pixels across, a kind's confidence at most 127.
constexpr int BoxMax = 64;
constexpr int PadPercent = 18;
constexpr int PadMin = 2;
constexpr int MinAcross = 4;
constexpr int TconfMax = 127;

int64_t FloorDiv(int64_t a, int64_t b) {
    const int64_t q = a / b;
    return (a % b != 0 && ((a < 0) != (b < 0))) ? q - 1 : q;
}

int64_t CeilDiv(int64_t a, int64_t b) {
    return -FloorDiv(-a, b);
}

/// Two boxes of one line block: one kind, one orientation, overlapping along the line, a gap
/// across it at most the larger size across, sizes across within 3 : 2.
bool Joins(const Spotter::Box& a, const Spotter::Box& b) {
    if (a.tag != b.tag || a.vertical != b.vertical) {
        return false;
    }
    int overlap, gap, sa, sb;
    if (a.vertical) {
        overlap = std::min(a.y + a.h, b.y + b.h) - std::max(a.y, b.y);
        gap = std::max(a.x, b.x) - std::min(a.x + a.w, b.x + b.w);
        sa = a.w;
        sb = b.w;
    } else {
        overlap = std::min(a.x + a.w, b.x + b.w) - std::max(a.x, b.x);
        gap = std::max(a.y, b.y) - std::min(a.y + a.h, b.y + b.h);
        sa = a.h;
        sb = b.h;
    }
    return overlap > 0 && gap <= std::max(sa, sb) && 2 * std::max(sa, sb) <= 3 * std::min(sa, sb);
}

/// The boxes of a block in reading order: rows (columns for vertical text) that overlap by half,
/// each read along.
std::vector<Spotter::Box> OrderBlock(std::vector<Spotter::Box> members) {
    const bool vertical = members.front().vertical;
    if (vertical) {
        std::stable_sort(members.begin(), members.end(), [](const Spotter::Box& a, const Spotter::Box& b) {
            return std::make_tuple(-(a.x + a.w), a.y, a.x, a.w, a.h) < std::make_tuple(-(b.x + b.w), b.y, b.x, b.w, b.h);
        });
    } else {
        std::stable_sort(members.begin(), members.end(), [](const Spotter::Box& a, const Spotter::Box& b) {
            return std::make_tuple(a.y, a.x, a.h, a.w) < std::make_tuple(b.y, b.x, b.h, b.w);
        });
    }
    auto lo = [&](const Spotter::Box& b) { return vertical ? b.x : b.y; };
    auto size = [&](const Spotter::Box& b) { return vertical ? b.w : b.h; };
    auto by_row = [&](const Spotter::Box& a, const Spotter::Box& b) {
        return vertical ? std::make_tuple(a.y, -(a.x + a.w), a.h, a.w) < std::make_tuple(b.y, -(b.x + b.w), b.h, b.w)
                        : std::make_tuple(a.x, a.y, a.h, a.w) < std::make_tuple(b.x, b.y, b.h, b.w);
    };
    std::vector<Spotter::Box> out, run;
    auto flush = [&] {
        std::stable_sort(run.begin(), run.end(), by_row);
        out.insert(out.end(), run.begin(), run.end());
        run.clear();
    };
    for (const Spotter::Box& it : members) {
        if (!run.empty()) {
            const Spotter::Box& f = run.front();
            const int overlap = std::min(lo(it) + size(it), lo(f) + size(f)) - std::max(lo(it), lo(f));
            if (2 * overlap >= std::min(size(it), size(f))) {
                run.push_back(it);
                continue;
            }
            flush();
        }
        run.push_back(it);
    }
    flush();
    return out;
}

} // namespace

struct Spotter::Model {
    std::shared_ptr<Runtime> runtime;
    OrtSession* session{};
    int tags{4}, half_above{480}, half_above_h{}, conf_min{1}, min_cells{2}, stride{4};

    ~Model() {
        if (session) {
            runtime->api->ReleaseSession(session);
        }
    }

    std::string Meta(OrtModelMetadata* meta, const char* key) const {
        char* value = nullptr;
        std::string out;
        if (runtime->Failed(runtime->api->ModelMetadataLookupCustomMetadataMap(meta, runtime->allocator, key, &value)).empty() && value) {
            out = value;
            runtime->Drop(runtime->api->AllocatorFree(runtime->allocator, value));
        }
        return out;
    }

    /// The network's head for an input of width by height: 32 channels of rows by cols.
    bool Run(std::vector<uint8_t>& input, int width, int height, std::vector<int8_t>& head, int& rows, int& cols, std::string* error) {
        const OrtApi* api = runtime->api;
        const int64_t shape[] = {1, 1, height, width};
        OrtValue* in = nullptr;
        OrtValue* out = nullptr;
        std::string failed = runtime->Failed(api->CreateTensorWithDataAsOrtValue(runtime->memory, input.data(), input.size(), shape, 4,
                                                                                ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8, &in));
        const char* input_names[] = {"grey"};
        const char* output_names[] = {"head"};
        if (failed.empty()) {
            failed = runtime->Failed(api->Run(session, nullptr, input_names, &in, 1, output_names, 1, &out));
        }
        head.clear();
        rows = cols = 0;
        if (failed.empty()) {
            OrtTensorTypeAndShapeInfo* info = nullptr;
            failed = runtime->Failed(api->GetTensorTypeAndShape(out, &info));
            if (failed.empty()) {
                size_t dims = 0;
                runtime->Drop(api->GetDimensionsCount(info, &dims));
                if (dims == 4) {
                    int64_t each[4] = {};
                    runtime->Drop(api->GetDimensions(info, each, 4));
                    if (each[1] == 16 + 4 * tags) {
                        rows = static_cast<int>(each[2]);
                        cols = static_cast<int>(each[3]);
                    }
                }
                api->ReleaseTensorTypeAndShapeInfo(info);
                if (rows <= 0 || cols <= 0) {
                    failed = "the spotter's answer has another shape";
                }
            }
            void* data = nullptr;
            if (failed.empty()) {
                failed = runtime->Failed(api->GetTensorMutableData(out, &data));
            }
            if (failed.empty() && data) {
                const size_t count = static_cast<size_t>(16 + 4 * tags) * static_cast<size_t>(rows) * static_cast<size_t>(cols);
                head.assign(static_cast<const int8_t*>(data), static_cast<const int8_t*>(data) + count);
            }
        }
        if (out) {
            api->ReleaseValue(out);
        }
        if (in) {
            api->ReleaseValue(in);
        }
        if (!failed.empty() && error) {
            *error = failed;
        }
        return failed.empty();
    }
};

Spotter::Spotter() = default;
Spotter::~Spotter() = default;

std::unique_ptr<Spotter> Spotter::Open(const std::shared_ptr<Runtime>& runtime, const std::string& path, int threads, std::string* error) {
    const OrtApi* api = runtime->api;
    const std::string bytes = ReadFile(path);
    if (bytes.empty()) {
        if (error) {
            *error = "missing " + path;
        }
        return nullptr;
    }
    auto model = std::make_unique<Model>();
    model->runtime = runtime;
    OrtSessionOptions* options = nullptr;
    std::string failed = runtime->Failed(api->CreateSessionOptions(&options));
    if (failed.empty()) {
        runtime->Drop(api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL));
        runtime->Drop(api->SetIntraOpNumThreads(options, std::max(1, threads)));
        runtime->Drop(api->SetInterOpNumThreads(options, 1));
        runtime->Drop(api->AddSessionConfigEntry(options, "session.intra_op.allow_spinning", "0"));
        runtime->Drop(api->AddSessionConfigEntry(options, "session.inter_op.allow_spinning", "0"));
        failed = runtime->Failed(api->CreateSessionFromArray(runtime->env, bytes.data(), bytes.size(), options, &model->session));
    }
    if (options) {
        api->ReleaseSessionOptions(options);
    }
    OrtModelMetadata* meta = nullptr;
    if (failed.empty()) {
        failed = runtime->Failed(api->SessionGetModelMetadata(model->session, &meta));
    }
    if (failed.empty()) {
        const std::string kind = model->Meta(meta, "vocr.kind");
        if (kind != "spotter" && kind != "\"spotter\"") {
            failed = "not VOCR's spotter";
        }
        auto number = [&](const char* key, int fallback) {
            const std::string said = model->Meta(meta, key);
            return said.empty() ? fallback : std::atoi(said.c_str());
        };
        model->tags = number("vocr.tags", 4);
        model->half_above = number("vocr.half_above", 480);
        model->half_above_h = number("vocr.half_above_h", 0);
        model->conf_min = number("vocr.conf_min", 1);
        model->min_cells = number("vocr.min_cells", 2);
        model->stride = number("vocr.map_stride", 4);
        api->ReleaseModelMetadata(meta);
        if (failed.empty() && (model->tags < 0 || model->tags > 16 || model->stride <= 0)) {
            failed = "the spotter's settings are out of range";
        }
    }
    if (!failed.empty()) {
        if (error) {
            *error = path + ": " + failed;
        }
        return nullptr;
    }
    std::unique_ptr<Spotter> spotter(new Spotter());
    spotter->model = std::move(model);
    return spotter;
}

int Spotter::ScaleOf(int frame_width, int frame_height) const {
    const bool wide = model->half_above > 0 && frame_width > model->half_above;
    const bool tall = model->half_above_h > 0 && frame_height > model->half_above_h;
    return wide || tall ? 2 : 1;
}

std::vector<uint8_t> Spotter::Halve(const std::vector<uint8_t>& grey, int width, int height, int& half_width, int& half_height) {
    half_width = (width + 1) / 2;
    half_height = (height + 1) / 2;
    std::vector<uint8_t> out(static_cast<size_t>(half_width) * static_cast<size_t>(half_height));
    auto at = [&](int x, int y) { return static_cast<int>(grey[static_cast<size_t>(std::min(y, height - 1)) * width + std::min(x, width - 1)]); };
    for (int y = 0; y < half_height; ++y) {
        for (int x = 0; x < half_width; ++x) {
            const int sum = at(2 * x, 2 * y) + at(2 * x + 1, 2 * y) + at(2 * x, 2 * y + 1) + at(2 * x + 1, 2 * y + 1);
            out[static_cast<size_t>(y) * half_width + x] = static_cast<uint8_t>((sum + 2) >> 2);
        }
    }
    return out;
}

bool Spotter::Spot(const std::vector<uint8_t>& grey, int width, int height, int scale, std::vector<Box>& out, std::string* error) {
    out.clear();
    if (width <= 0 || height <= 0 || width > MaxSide || height > MaxSide || grey.size() < static_cast<size_t>(width) * height) {
        if (error) {
            *error = "the spotter reads 1 to 2048 pixels a side";
        }
        return false;
    }
    const int f = scale == 2 ? 2 : 1;
    int xw = width, xh = height;
    std::vector<uint8_t> input = f == 2 ? Halve(grey, width, height, xw, xh) : grey;
    input.resize(static_cast<size_t>(xw) * xh);
    std::vector<int8_t> head;
    int hn = 0, wn = 0;
    if (!model->Run(input, xw, xh, head, hn, wn, error)) {
        return false;
    }

    // The decode's maps at the head's stride: K (kernel), O (orientation), A1 and A2 (the line's
    // edges across), then one map per kind. The head has each for the four cells of a 2 x 2.
    const int tags = model->tags;
    const int planes = 4 + tags;
    const int mh = std::min(2 * hn, (xh + 3) / 4);
    const int mw = std::min(2 * wn, (xw + 3) / 4);
    std::vector<int> maps(static_cast<size_t>(planes) * mh * mw);
    auto map_at = [&](int plane, int y, int x) -> int& { return maps[(static_cast<size_t>(plane) * mh + y) * mw + x]; };
    auto head_at = [&](int channel, int y, int x) { return static_cast<int>(head[(static_cast<size_t>(channel) * hn + y) * wn + x]); };
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            for (int i = 0; i < hn && 2 * i + dy < mh; ++i) {
                for (int j = 0; j < wn && 2 * j + dx < mw; ++j) {
                    for (int c = 0; c < 4; ++c) {
                        map_at(c, 2 * i + dy, 2 * j + dx) = head_at(4 * (2 * dy + dx) + c, i, j);
                    }
                    for (int t = 0; t < tags; ++t) {
                        map_at(4 + t, 2 * i + dy, 2 * j + dx) = head_at(16 + tags * (2 * dy + dx) + t, i, j);
                    }
                }
            }
        }
    }

    // Each 4-connected part of the kernel map is a line.
    struct Candidate {
        std::tuple<int, int64_t, int, int, int, int, int, int> key;
        Box box;
    };
    std::vector<Candidate> found;
    std::vector<int> seen(static_cast<size_t>(mh) * mw, 0);
    std::vector<std::pair<int, int>> cells, stack;
    const int s = model->stride;
    for (int y0 = 0; y0 < mh; ++y0) {
        for (int x0 = 0; x0 < mw; ++x0) {
            if (seen[static_cast<size_t>(y0) * mw + x0] || map_at(0, y0, x0) <= 0) {
                continue;
            }
            cells.clear();
            stack.assign(1, {y0, x0});
            seen[static_cast<size_t>(y0) * mw + x0] = 1;
            while (!stack.empty()) {
                const auto [y, x] = stack.back();
                stack.pop_back();
                cells.emplace_back(y, x);
                const int next[4][2] = {{y - 1, x}, {y + 1, x}, {y, x - 1}, {y, x + 1}};
                for (const auto& n : next) {
                    if (n[0] >= 0 && n[0] < mh && n[1] >= 0 && n[1] < mw && !seen[static_cast<size_t>(n[0]) * mw + n[1]] &&
                        map_at(0, n[0], n[1]) > 0) {
                        seen[static_cast<size_t>(n[0]) * mw + n[1]] = 1;
                        stack.emplace_back(n[0], n[1]);
                    }
                }
            }
            const int64_t n = static_cast<int64_t>(cells.size());
            if (n < model->min_cells) {
                continue;
            }
            int64_t sum_k = 0, sum_o = 0;
            for (const auto& [y, x] : cells) {
                sum_k += map_at(0, y, x);
                sum_o += map_at(1, y, x);
            }
            const int conf = static_cast<int>(sum_k / n);
            if (conf < model->conf_min) {
                continue;
            }
            const bool vertical = sum_o > 0;
            int64_t near_sum = 0, far_sum = 0;
            int along_min = 1 << 30, along_max = -1;
            for (const auto& [y, x] : cells) {
                const int across = vertical ? x : y;
                const int along = vertical ? y : x;
                const int64_t c2 = 2 * s * across + s - 1;
                near_sum += c2 - map_at(2, y, x);
                far_sum += c2 + map_at(3, y, x);
                along_min = std::min(along_min, along);
                along_max = std::max(along_max, along);
            }
            const int64_t near_edge = FloorDiv(f * near_sum, 2 * n);
            const int64_t far_edge = CeilDiv(f * far_sum, 2 * n);
            const int64_t lo = static_cast<int64_t>(f) * s * along_min;
            const int64_t hi = static_cast<int64_t>(f) * s * (along_max + 1);
            const int64_t across = far_edge - near_edge;
            if (across < MinAcross * f) {
                continue;
            }
            const int64_t pad = std::max<int64_t>(PadMin, (across * PadPercent + 50) / 100);
            int64_t bx0, bx1, by0, by1;
            if (vertical) {
                bx0 = near_edge - pad, bx1 = far_edge + pad, by0 = lo - pad, by1 = hi + pad;
            } else {
                bx0 = lo - pad, bx1 = hi + pad, by0 = near_edge - pad, by1 = far_edge + pad;
            }
            bx0 = std::max<int64_t>(0, bx0), by0 = std::max<int64_t>(0, by0);
            bx1 = std::min<int64_t>(width, bx1), by1 = std::min<int64_t>(height, by1);
            if (bx1 <= bx0 || by1 <= by0) {
                continue;
            }
            // Its kind: the one with the largest sum, none (0) where no sum is above 0.
            std::vector<int64_t> scores(1, 0);
            for (int t = 0; t < tags; ++t) {
                int64_t sum = 0;
                for (const auto& [y, x] : cells) {
                    sum += map_at(4 + t, y, x);
                }
                scores.push_back(sum);
            }
            int tag = 0;
            for (int c = 1; c < static_cast<int>(scores.size()); ++c) {
                if (scores[static_cast<size_t>(c)] > scores[static_cast<size_t>(tag)]) {
                    tag = c;
                }
            }
            int tconf = 0;
            if (scores.size() > 1) {
                int64_t second = INT64_MIN;
                for (int c = 0; c < static_cast<int>(scores.size()); ++c) {
                    if (c != tag) {
                        second = std::max(second, scores[static_cast<size_t>(c)]);
                    }
                }
                tconf = static_cast<int>(std::min<int64_t>(TconfMax, FloorDiv(scores[static_cast<size_t>(tag)] - second, n)));
            }
            Box box{static_cast<int>(bx0), static_cast<int>(by0), static_cast<int>(bx1 - bx0), static_cast<int>(by1 - by0), vertical, conf, false, 0, tag, tconf};
            found.push_back({{-conf, -n, vertical ? 1 : 0, box.y, box.x, box.h, box.w, tag}, box});
        }
    }
    std::sort(found.begin(), found.end(), [](const Candidate& a, const Candidate& b) {
        const auto ka = std::make_tuple(a.key, a.box.x, a.box.y, a.box.w, a.box.h, a.box.vertical, a.box.conf, a.box.tag, a.box.tconf);
        const auto kb = std::make_tuple(b.key, b.box.x, b.box.y, b.box.w, b.box.h, b.box.vertical, b.box.conf, b.box.tag, b.box.tconf);
        return ka < kb;
    });
    if (found.size() > BoxMax) {
        found.resize(BoxMax);
    }
    std::vector<uint8_t> cut;
    for (Candidate& c : found) {
        Box& b = c.box;
        cut.resize(static_cast<size_t>(b.w) * b.h);
        for (int y = 0; y < b.h; ++y) {
            std::copy_n(grey.data() + static_cast<size_t>(b.y + y) * width + b.x, b.w, cut.data() + static_cast<size_t>(y) * b.w);
        }
        b.dark = VocrReader::Dark(cut, b.w, b.h);
        out.push_back(b);
    }
    GroupAndOrder(out);
    return true;
}

void Spotter::GroupAndOrder(std::vector<Box>& boxes) {
    auto whole = [](const Box& b) { return std::make_tuple(b.x, b.y, b.w, b.h, b.vertical, b.conf, b.dark, b.tag, b.tconf); };
    std::sort(boxes.begin(), boxes.end(), [&](const Box& a, const Box& b) { return whole(a) < whole(b); });
    const size_t n = boxes.size();
    std::vector<size_t> parent(n);
    std::iota(parent.begin(), parent.end(), 0);
    auto find = [&](size_t a) {
        while (parent[a] != a) {
            parent[a] = parent[parent[a]];
            a = parent[a];
        }
        return a;
    };
    for (size_t i = 0; i < n; ++i) {
        for (size_t j = i + 1; j < n; ++j) {
            if (Joins(boxes[i], boxes[j])) {
                const size_t ri = find(i), rj = find(j);
                if (ri != rj) {
                    parent[std::max(ri, rj)] = std::min(ri, rj);
                }
            }
        }
    }
    struct Group {
        Box bound; ///< x, y, w, h of all, with the first member's orientation and kind
        std::vector<Box> members;
    };
    std::vector<Group> groups;
    std::vector<int> group_of(n, -1);
    for (size_t i = 0; i < n; ++i) {
        const size_t root = find(i);
        if (group_of[root] < 0) {
            group_of[root] = static_cast<int>(groups.size());
            groups.push_back({});
        }
        groups[static_cast<size_t>(group_of[root])].members.push_back(boxes[i]);
    }
    for (Group& g : groups) {
        int x0 = INT32_MAX, y0 = INT32_MAX, x1 = INT32_MIN, y1 = INT32_MIN;
        for (const Box& b : g.members) {
            x0 = std::min(x0, b.x), y0 = std::min(y0, b.y);
            x1 = std::max(x1, b.x + b.w), y1 = std::max(y1, b.y + b.h);
        }
        g.bound = Box{x0, y0, x1 - x0, y1 - y0, g.members.front().vertical, 0, false, 0, g.members.front().tag, 0};
        g.members = OrderBlock(g.members);
    }
    std::stable_sort(groups.begin(), groups.end(), [](const Group& a, const Group& b) {
        return std::make_tuple(a.bound.y, a.bound.x, a.bound.h, a.bound.w, a.bound.tag) <
               std::make_tuple(b.bound.y, b.bound.x, b.bound.h, b.bound.w, b.bound.tag);
    });
    // Blocks in rows that overlap by half, each row read from the left (from the right where all
    // of it is vertical).
    std::vector<Group> ordered, run;
    auto flush = [&] {
        const bool all_vertical = std::all_of(run.begin(), run.end(), [](const Group& g) { return g.bound.vertical; });
        std::stable_sort(run.begin(), run.end(), [&](const Group& a, const Group& b) {
            const Box& p = a.bound;
            const Box& q = b.bound;
            return all_vertical ? std::make_tuple(-(p.x + p.w), p.y, p.h, p.w, p.tag) < std::make_tuple(-(q.x + q.w), q.y, q.h, q.w, q.tag)
                                : std::make_tuple(p.x, p.y, p.h, p.w, p.tag) < std::make_tuple(q.x, q.y, q.h, q.w, q.tag);
        });
        ordered.insert(ordered.end(), run.begin(), run.end());
        run.clear();
    };
    for (Group& g : groups) {
        if (!run.empty()) {
            const Box& f = run.front().bound;
            const Box& b = g.bound;
            const int overlap = std::min(b.y + b.h, f.y + f.h) - std::max(b.y, f.y);
            if (2 * overlap >= std::min(b.h, f.h)) {
                run.push_back(std::move(g));
                continue;
            }
            flush();
        }
        run.push_back(std::move(g));
    }
    if (!run.empty()) {
        flush();
    }
    boxes.clear();
    for (size_t k = 0; k < ordered.size(); ++k) {
        for (Box b : ordered[k].members) {
            b.block = static_cast<int>(k);
            boxes.push_back(b);
        }
    }
}

} // namespace Ocr
