// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vocr_reader.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>

#include "ort_runtime.h"

namespace Ocr {

namespace {

constexpr int CellUnit = 16; ///< Character cells are kept in 1/16 pixel

// The calibration groups of a class's text.
const std::u32string Close = U"、。，．」』）】〉》〕｝］〙〗”’";
const std::u32string Open = U"「『（【〈《〔｛［〘〖“‘";
const std::u32string Dots = U"…‥・";
const std::u32string Small = U"ぁぃぅぇぉっゃゅょゎゕゖァィゥェォッャュョヮヵヶㇰㇱㇲㇳㇴㇵㇶㇷㇸㇹㇺㇻㇼㇽㇾㇿ";
const std::u32string Long = U"ー―─～〜－";
const std::u32string Mark = U"！？♪☆★♥♡※";

int GroupOf(const std::u32string& text) {
    if (text.size() != 1) {
        return 0;
    }
    const char32_t c = text[0];
    const std::u32string* sets[] = {&Close, &Open, &Dots, &Small, &Long, &Mark};
    for (int i = 0; i < 6; ++i) {
        if (sets[i]->find(c) != std::u32string::npos) {
            return i + 1;
        }
    }
    return (c < 0x80 || (c >= 0xFF61 && c <= 0xFF9F)) ? 7 : 0;
}

/// Python's rounded integer division, to the nearest with halves away from zero.
int64_t DivRound(int64_t a, int64_t b) {
    return a >= 0 ? (a + b / 2) / b : -((-a + b / 2) / b);
}

// ---- The model's metadata, a little JSON ----

void SkipSpace(const std::string& s, size_t& i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == '\n' || s[i] == '\r' || s[i] == '\t')) {
        ++i;
    }
}

void PutUtf8(std::string& out, char32_t c) {
    if (c < 0x80) {
        out.push_back(static_cast<char>(c));
    } else if (c < 0x800) {
        out.push_back(static_cast<char>(0xC0 | (c >> 6)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else if (c < 0x10000) {
        out.push_back(static_cast<char>(0xE0 | (c >> 12)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    } else {
        out.push_back(static_cast<char>(0xF0 | (c >> 18)));
        out.push_back(static_cast<char>(0x80 | ((c >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((c >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (c & 0x3F)));
    }
}

/// A JSON string at `i` (its opening quote), as UTF-8; false where it is not one.
bool JsonString(const std::string& s, size_t& i, std::string& out) {
    if (i >= s.size() || s[i] != '"') {
        return false;
    }
    ++i;
    out.clear();
    while (i < s.size() && s[i] != '"') {
        if (s[i] != '\\') {
            out.push_back(s[i++]);
            continue;
        }
        if (++i >= s.size()) {
            return false;
        }
        const char e = s[i++];
        switch (e) {
        case 'n': out.push_back('\n'); break;
        case 't': out.push_back('\t'); break;
        case 'r': out.push_back('\r'); break;
        case 'b': out.push_back('\b'); break;
        case 'f': out.push_back('\f'); break;
        case 'u': {
            auto hex = [&](char32_t& value) {
                if (i + 4 > s.size()) {
                    return false;
                }
                value = static_cast<char32_t>(std::strtoul(s.substr(i, 4).c_str(), nullptr, 16));
                i += 4;
                return true;
            };
            char32_t c = 0;
            if (!hex(c)) {
                return false;
            }
            if (c >= 0xD800 && c <= 0xDBFF && i + 6 <= s.size() && s[i] == '\\' && s[i + 1] == 'u') {
                i += 2;
                char32_t low = 0;
                if (!hex(low)) {
                    return false;
                }
                c = 0x10000 + ((c - 0xD800) << 10) + (low - 0xDC00);
            }
            PutUtf8(out, c);
            break;
        }
        default: out.push_back(e); break;
        }
    }
    if (i >= s.size()) {
        return false;
    }
    ++i;
    return true;
}

/// A JSON array of strings.
bool JsonStrings(const std::string& s, std::vector<std::u32string>& out) {
    size_t i = 0;
    SkipSpace(s, i);
    if (i >= s.size() || s[i] != '[') {
        return false;
    }
    ++i;
    out.clear();
    std::string one;
    for (;;) {
        SkipSpace(s, i);
        if (i < s.size() && s[i] == ']') {
            return true;
        }
        if (!JsonString(s, i, one)) {
            return false;
        }
        out.push_back(Utf32(one));
        SkipSpace(s, i);
        if (i < s.size() && s[i] == ',') {
            ++i;
        }
    }
}

/// A JSON array of integers.
std::vector<int64_t> JsonIntegers(const std::string& s) {
    std::vector<int64_t> out;
    size_t i = s.find('[');
    if (i == std::string::npos) {
        return out;
    }
    ++i;
    while (i < s.size() && s[i] != ']') {
        char* end = nullptr;
        const long long value = std::strtoll(s.c_str() + i, &end, 10);
        if (end == s.c_str() + i) {
            ++i;
            continue;
        }
        out.push_back(value);
        i = static_cast<size_t>(end - s.c_str());
    }
    return out;
}

// ---- The line's preparation ----

/// The two source places and the weight of the second for each of n_out places resized from
/// n_in, as OpenCV's INTER_LINEAR works them out (double, then float).
void Coefficients(int n_out, int n_in, std::vector<int64_t>& source, std::vector<float>& weight) {
    const double scale = 1.0 / (static_cast<double>(n_out) / static_cast<double>(n_in));
    source.resize(static_cast<size_t>(n_out));
    weight.resize(static_cast<size_t>(n_out));
    for (int i = 0; i < n_out; ++i) {
        const double t = (static_cast<double>(i) + 0.5) * scale;
        float f = static_cast<float>(t - 0.5);
        auto s = static_cast<int64_t>(f);
        if (static_cast<float>(s) > f) {
            --s;
        }
        f = f - static_cast<float>(s);
        source[static_cast<size_t>(i)] = s;
        weight[static_cast<size_t>(i)] = f;
    }
}

/// Rounded half to even (the default rounding of the processor).
int64_t RoundEven(float v) {
    return static_cast<int64_t>(std::nearbyint(v));
}

int ResizedWidth(int w, int h, int height, int max_width, int min_width) {
    const int64_t num = static_cast<int64_t>(w) * height;
    int64_t q = (2 * num + h) / (2 * static_cast<int64_t>(h));
    if ((2 * num + h) % (2 * static_cast<int64_t>(h)) == 0 && (q & 1)) {
        --q;
    }
    return static_cast<int>(std::max<int64_t>(min_width, std::min<int64_t>(max_width, q)));
}

} // namespace

// ---- The model ----

struct VocrReader::Model {
    std::shared_ptr<Runtime> runtime;
    OrtSession* session{};
    std::vector<std::u32string> vocab;
    std::vector<int> groups;
    std::vector<int64_t> cal;
    int height{32}, stride{8}, max_width{1024}, min_width{8};
    bool sections{};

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

    /// The model's best class for each frame of the prepared line.
    bool Run(std::vector<uint8_t>& grey, int width, std::vector<int64_t>& best, std::vector<float>& top, int& top_k, std::string* error) {
        const OrtApi* api = runtime->api;
        const int64_t grey_shape[] = {1, 1, height, width};
        OrtValue* inputs[2] = {nullptr, nullptr};
        bool on = true;
        std::string failed = runtime->Failed(api->CreateTensorWithDataAsOrtValue(runtime->memory, grey.data(), grey.size(), grey_shape, 4,
                                                                                ONNX_TENSOR_ELEMENT_DATA_TYPE_UINT8, &inputs[0]));
        if (failed.empty() && sections) {
            failed = runtime->Failed(
                api->CreateTensorWithDataAsOrtValue(runtime->memory, &on, sizeof on, nullptr, 0, ONNX_TENSOR_ELEMENT_DATA_TYPE_BOOL, &inputs[1]));
        }
        const char* input_names[] = {"grey", "head_sections"};
        const char* output_names[] = {"best", "topk_logits"};
        OrtValue* outputs[2] = {nullptr, nullptr};
        if (failed.empty()) {
            failed = runtime->Failed(api->Run(session, nullptr, input_names, inputs, sections ? 2 : 1, output_names, 2, outputs));
        }
        best.clear();
        top.clear();
        top_k = 0;
        for (int k = 0; failed.empty() && k < 2; ++k) {
            OrtTensorTypeAndShapeInfo* shape = nullptr;
            failed = runtime->Failed(api->GetTensorTypeAndShape(outputs[k], &shape));
            size_t count = 0;
            size_t dims = 0;
            int64_t last = 0;
            if (failed.empty()) {
                runtime->Drop(api->GetTensorShapeElementCount(shape, &count));
                runtime->Drop(api->GetDimensionsCount(shape, &dims));
                if (dims > 0) {
                    std::vector<int64_t> each(dims);
                    runtime->Drop(api->GetDimensions(shape, each.data(), dims));
                    last = each.back();
                }
                api->ReleaseTensorTypeAndShapeInfo(shape);
            }
            void* data = nullptr;
            if (failed.empty() && count > 0) {
                failed = runtime->Failed(api->GetTensorMutableData(outputs[k], &data));
            }
            if (failed.empty() && data) {
                if (k == 0) {
                    best.assign(static_cast<const int64_t*>(data), static_cast<const int64_t*>(data) + count);
                } else {
                    top.assign(static_cast<const float*>(data), static_cast<const float*>(data) + count);
                    top_k = static_cast<int>(last);
                }
            }
        }
        for (OrtValue* value : outputs) {
            if (value) {
                api->ReleaseValue(value);
            }
        }
        for (OrtValue* value : inputs) {
            if (value) {
                api->ReleaseValue(value);
            }
        }
        if (!failed.empty() && error) {
            *error = failed;
        }
        return failed.empty();
    }
};

VocrReader::VocrReader() = default;
VocrReader::~VocrReader() = default;

std::unique_ptr<VocrReader> VocrReader::Open(const std::shared_ptr<Runtime>& runtime, const std::string& path, int threads,
                                             std::string* error) {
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
        if ((kind != "recognizer" && kind != "\"recognizer\"") || !JsonStrings(model->Meta(meta, "vocr.vocab"), model->vocab) ||
            model->vocab.empty()) {
            failed = "not one of VOCR's recognizers";
        }
        auto number = [&](const char* key, int fallback) {
            const std::string said = model->Meta(meta, key);
            return said.empty() ? fallback : std::atoi(said.c_str());
        };
        model->height = number("vocr.height", 32);
        model->stride = number("vocr.stride", 8);
        model->max_width = number("vocr.max_width", 1024);
        model->min_width = number("vocr.min_width", 8);
        model->cal = JsonIntegers(model->Meta(meta, "vocr.charbox_cal"));
        api->ReleaseModelMetadata(meta);
    }
    if (failed.empty()) {
        size_t count = 0;
        runtime->Drop(api->SessionGetInputCount(model->session, &count));
        model->sections = count > 1;
        for (const std::u32string& text : model->vocab) {
            model->groups.push_back(GroupOf(text));
        }
        if (model->cal.size() < 9) {
            model->cal.assign(9, 0);
        }
    }
    if (!failed.empty()) {
        if (error) {
            *error = path + ": " + failed;
        }
        return nullptr;
    }
    std::unique_ptr<VocrReader> reader(new VocrReader());
    reader->model = std::move(model);
    return reader;
}

bool VocrReader::Dark(const std::vector<uint8_t>& grey, int width, int height) {
    if (width <= 0 || height <= 0) {
        return false;
    }
    std::vector<int> border;
    border.reserve(static_cast<size_t>(2 * width + 2 * height));
    for (int x = 0; x < width; ++x) {
        border.push_back(grey[static_cast<size_t>(x)]);
    }
    for (int x = 0; x < width; ++x) {
        border.push_back(grey[static_cast<size_t>((height - 1) * width + x)]);
    }
    for (int y = 0; y < height; ++y) {
        border.push_back(grey[static_cast<size_t>(y * width)]);
    }
    for (int y = 0; y < height; ++y) {
        border.push_back(grey[static_cast<size_t>(y * width + width - 1)]);
    }
    std::sort(border.begin(), border.end());
    const int ground = border[border.size() / 2];
    int64_t counts[256] = {};
    for (uint8_t v : grey) {
        ++counts[v];
    }
    const int64_t n = static_cast<int64_t>(width) * height;
    auto first = [&](int64_t k) {
        int64_t sum = 0;
        for (int v = 0; v < 256; ++v) {
            sum += counts[v];
            if (sum >= k) {
                return v;
            }
        }
        return 255;
    };
    const int lo = first(n * 2 / 100);
    const int hi = first(n * 98 / 100);
    const int d = std::max(16, (hi - lo) / 4);
    int64_t darker = 0, lighter = 0;
    for (uint8_t v : grey) {
        darker += v < ground - d;
        lighter += v > ground + d;
    }
    return darker > 8 * lighter;
}

std::vector<uint8_t> VocrReader::Prepare(const std::vector<uint8_t>& grey_in, int w, int h, bool invert, int& resized) const {
    const int height = model->height;
    const int nw = ResizedWidth(w, h, height, model->max_width, model->min_width);
    resized = nw;
    const int padded = (nw + model->stride - 1) / model->stride * model->stride;
    std::vector<int64_t> sy, sx;
    std::vector<float> fy, fx;
    Coefficients(height, h, sy, fy);
    Coefficients(nw, w, sx, fx);
    std::vector<int64_t> r0(static_cast<size_t>(height)), r1(static_cast<size_t>(height)), b0(static_cast<size_t>(height)),
        b1(static_cast<size_t>(height));
    for (int y = 0; y < height; ++y) {
        const auto i = static_cast<size_t>(y);
        r0[i] = std::clamp<int64_t>(sy[i], 0, h - 1);
        r1[i] = std::clamp<int64_t>(sy[i] + 1, 0, h - 1);
        b0[i] = RoundEven((1.0f - fy[i]) * 2048.0f);
        b1[i] = RoundEven(fy[i] * 2048.0f);
    }
    std::vector<int64_t> c0(static_cast<size_t>(nw)), c1(static_cast<size_t>(nw)), a0(static_cast<size_t>(nw)), a1(static_cast<size_t>(nw));
    for (int x = 0; x < nw; ++x) {
        const auto i = static_cast<size_t>(x);
        int64_t s = sx[i];
        float f = fx[i];
        if (s < 0) {
            f = 0;
            s = 0;
        }
        if (s >= w - 1) {
            f = 0;
            s = w - 1;
        }
        c0[i] = s;
        c1[i] = s + 1 < w ? s + 1 : s;
        a0[i] = RoundEven((1.0f - f) * 2048.0f);
        a1[i] = RoundEven(f * 2048.0f);
    }
    auto at = [&](int64_t row, int64_t col) -> int64_t {
        const uint8_t v = grey_in[static_cast<size_t>(row * w + col)];
        return invert ? 255 - v : v;
    };
    std::vector<uint8_t> out(static_cast<size_t>(height) * static_cast<size_t>(padded));
    for (int y = 0; y < height; ++y) {
        const auto yi = static_cast<size_t>(y);
        for (int x = 0; x < padded; ++x) {
            const auto xi = static_cast<size_t>(std::min(x, nw - 1)); // the pad repeats the last column
            const int64_t h0 = at(r0[yi], c0[xi]) * a0[xi] + at(r0[yi], c1[xi]) * a1[xi];
            const int64_t h1 = at(r1[yi], c0[xi]) * a0[xi] + at(r1[yi], c1[xi]) * a1[xi];
            const int64_t v = (((b0[yi] * (h0 >> 4)) >> 16) + ((b1[yi] * (h1 >> 4)) >> 16) + 2) >> 2;
            out[yi * static_cast<size_t>(padded) + static_cast<size_t>(x)] = static_cast<uint8_t>(std::clamp<int64_t>(v, 0, 255));
        }
    }
    return out;
}

bool VocrReader::Read(const Picture& picture, const std::array<int, 4>& box, Line& out, std::string* error) {
    const int left = std::clamp(box[0], 0, picture.width);
    const int top = std::clamp(box[1], 0, picture.height);
    const int w = std::clamp(box[2], 0, picture.width) - left;
    const int h = std::clamp(box[3], 0, picture.height) - top;
    if (w <= 0 || h <= 0) {
        return false;
    }
    std::vector<uint8_t> grey(static_cast<size_t>(w) * static_cast<size_t>(h));
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const uint32_t p = picture.At(left + x, top + y);
            const uint32_t r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
            grey[static_cast<size_t>(y * w + x)] = static_cast<uint8_t>((77 * r + 150 * g + 29 * b) >> 8);
        }
    }
    if (!ReadGrey(grey, w, h, Dark(grey, w, h), out, error)) {
        return false;
    }
    for (Glyph& g : out.glyphs) {
        g.left += left, g.right += left, g.top += top, g.bottom += top;
    }
    return true;
}

bool VocrReader::ReadGrey(const std::vector<uint8_t>& grey, int w, int h, bool dark, Line& out, std::string* error) {
    out = Line{};
    if (w <= 0 || h <= 0 || grey.size() < static_cast<size_t>(w) * h) {
        return false;
    }
    int nw = 0;
    std::vector<uint8_t> input = Prepare(grey, w, h, dark, nw);
    const int padded = static_cast<int>(input.size()) / model->height;
    std::vector<int64_t> best;
    std::vector<float> topv;
    int top_k = 0;
    if (!model->Run(input, padded, best, topv, top_k, error)) {
        return false;
    }
    // Greedy CTC: a frame's class, where it is not the blank and not the frame before's.
    struct Span {
        int64_t cls;
        int f0, f1;
    };
    std::vector<Span> spans;
    int64_t last = 0;
    for (size_t t = 0; t < best.size(); ++t) {
        const int64_t c = best[t];
        if (c > 0 && c != last) {
            spans.push_back({c, static_cast<int>(t), static_cast<int>(t)});
        } else if (c > 0) {
            spans.back().f1 = static_cast<int>(t);
        }
        last = c;
    }
    out = Line{};
    out.upright = false;
    if (spans.empty()) {
        return true;
    }
    // Each character's cell: its first frame's calibrated centre, cut halfway to its neighbours.
    const std::vector<int64_t>& cal = model->cal;
    const int64_t wq = static_cast<int64_t>(w) * CellUnit;
    std::vector<int64_t> centre;
    for (const Span& s : spans) {
        const int group = s.cls < static_cast<int64_t>(model->groups.size()) ? model->groups[static_cast<size_t>(s.cls)] : 0;
        const int64_t r = CellUnit * (model->stride * s.f0 + model->stride / 2) + cal[0] + cal[static_cast<size_t>(1 + group)];
        centre.push_back(std::clamp<int64_t>(DivRound(r * w, nw), 0, wq));
    }
    const size_t n = centre.size();
    std::vector<int64_t> gaps;
    for (size_t i = 0; i + 1 < n; ++i) {
        gaps.push_back(centre[i + 1] - centre[i]);
    }
    std::sort(gaps.begin(), gaps.end());
    int64_t pitch = gaps.empty() ? static_cast<int64_t>(h) * CellUnit : gaps[(gaps.size() - 1) / 2];
    if (pitch <= 0) {
        pitch = static_cast<int64_t>(h) * CellUnit;
    }
    for (size_t i = 0; i < n; ++i) {
        const int64_t lo = i == 0 ? std::max<int64_t>(0, centre[0] - pitch / 2) : DivRound(centre[i - 1] + centre[i], 2);
        const int64_t hi = i + 1 == n ? std::min(wq, centre[n - 1] + pitch / 2) : DivRound(centre[i] + centre[i + 1], 2);
        // A frame's confidence: 1 / (1 + the sum of exp(v_j - v_0)) over its top classes.
        float confidence = 1.0f;
        if (top_k > 0 && static_cast<size_t>((spans[i].f0 + 1) * top_k) <= topv.size()) {
            const float* v = topv.data() + static_cast<size_t>(spans[i].f0) * static_cast<size_t>(top_k);
            float sum = 1.0f;
            for (int j = 1; j < top_k; ++j) {
                sum += std::exp(std::clamp(v[j] - v[0], -30.0f, 0.0f));
            }
            confidence = 1.0f / sum;
        }
        const std::u32string& text = spans[i].cls < static_cast<int64_t>(model->vocab.size()) ? model->vocab[static_cast<size_t>(spans[i].cls)]
                                                                                              : std::u32string();
        const int x0 = static_cast<int>(lo / CellUnit);
        const int x1 = static_cast<int>(std::max(lo, hi) / CellUnit);
        for (char32_t c : text) {
            out.glyphs.push_back(Glyph{c, x0, 0, std::max(x1, x0 + 1), h, confidence});
        }
    }
    return true;
}

} // namespace Ocr
