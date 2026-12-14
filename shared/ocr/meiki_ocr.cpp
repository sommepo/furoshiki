// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "meiki_ocr.h"

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <map>
#include <mutex>
#include <utility>

#include "ort_runtime.h"

namespace Ocr {

namespace {

constexpr int DetectWidth = 960;
constexpr int DetectHeight = 544;
constexpr float DetectThreshold = 0.5f;
constexpr int ReadWidth = 960;
constexpr int ReadHeight = 32;
constexpr float ReadThreshold = 0.1f;
constexpr int UprightWidth = 32;
constexpr int UprightHeight = 480;
constexpr int UprightContent = 420;
constexpr int UprightOverlap = 64;
constexpr float Overlap = 0.3f;
constexpr float Epsilon = 1e-6f;
/// Punctuation weighs less where it lies over a character of text.
constexpr float PunctuationFactor = 0.2f;

/// Pairs the model is known to read the wrong way round.
const std::pair<std::u32string, std::u32string> Swapped[] = {
    {U"儡傀", U"傀儡"}, {U"談冗", U"冗談"}, {U"汰淘", U"淘汰"}, {U"沱滂", U"滂沱"},
    {U"攣痙", U"痙攣"}, {U"酊酩", U"酩酊"}, {U"麭麺", U"麺麭"}, {U"哭慟", U"慟哭"},
};

/// Unicode's punctuation classes (Pc, Pd, Ps, Pe, Pi, Pf, Po) for the characters a Japanese
/// game shows.
bool IsPunctuation(char32_t c) {
    if (c < 0x80) {
        return std::u32string_view(U"!\"#%&'()*,-./:;?@[\\]_{}").find(c) != std::u32string_view::npos;
    }
    if (c >= 0xFF01 && c <= 0xFF5E) {
        return IsPunctuation(c - 0xFEE0);
    }
    if (c >= 0xFF5F && c <= 0xFF65) {
        return true;
    }
    if (c >= 0x2010 && c <= 0x2027) {
        return true;
    }
    if (c >= 0x2030 && c <= 0x205E) {
        return c != 0x2044 && c != 0x2052;
    }
    if (c >= 0x3001 && c <= 0x3003) {
        return true;
    }
    if (c >= 0x3008 && c <= 0x3011) {
        return true;
    }
    if (c >= 0x3014 && c <= 0x301F) {
        return true;
    }
    return c == 0x3030 || c == 0x303D || c == 0x30A0 || c == 0x30FB || c == 0x00A1 || c == 0x00A7 || c == 0x00AB ||
           c == 0x00B6 || c == 0x00B7 || c == 0x00BB || c == 0x00BF;
}



} // namespace


// ---- A model ----

struct MeikiOcr::Session {
    std::shared_ptr<Runtime> runtime;
    OrtSession* session{};
    std::vector<std::string> inputs, outputs;
    std::vector<ONNXTensorElementDataType> input_types;

    ~Session() {
        if (session) {
            runtime->api->ReleaseSession(session);
        }
    }

    static std::unique_ptr<Session> Open(const std::shared_ptr<Runtime>& runtime, const std::string& path, int threads,
                                         std::string* error) {
        const OrtApi* api = runtime->api;
        const std::string model = ReadFile(path);
        if (model.empty()) {
            if (error) {
                *error = "missing " + path;
            }
            return nullptr;
        }
        OrtSessionOptions* options = nullptr;
        std::string failed = runtime->Failed(api->CreateSessionOptions(&options));
        if (failed.empty()) {
            runtime->Drop(api->SetSessionGraphOptimizationLevel(options, ORT_ENABLE_ALL));
            runtime->Drop(api->SetIntraOpNumThreads(options, threads));
            runtime->Drop(api->SetInterOpNumThreads(options, 1));
            // Threads that wait for work sleep: spinning would take a processor from the game.
            runtime->Drop(api->AddSessionConfigEntry(options, "session.intra_op.allow_spinning", "0"));
            runtime->Drop(api->AddSessionConfigEntry(options, "session.inter_op.allow_spinning", "0"));
        }
        auto out = std::make_unique<Session>();
        out->runtime = runtime;
        if (failed.empty()) {
            failed = runtime->Failed(api->CreateSessionFromArray(runtime->env, model.data(), model.size(), options, &out->session));
        }
        if (options) {
            api->ReleaseSessionOptions(options);
        }
        size_t count = 0;
        if (failed.empty()) {
            failed = runtime->Failed(api->SessionGetInputCount(out->session, &count));
        }
        for (size_t i = 0; failed.empty() && i < count; ++i) {
            char* name = nullptr;
            failed = runtime->Failed(api->SessionGetInputName(out->session, i, runtime->allocator, &name));
            if (!failed.empty()) {
                break;
            }
            out->inputs.emplace_back(name);
            runtime->Drop(api->AllocatorFree(runtime->allocator, name));
            OrtTypeInfo* type = nullptr;
            failed = runtime->Failed(api->SessionGetInputTypeInfo(out->session, i, &type));
            if (!failed.empty()) {
                break;
            }
            const OrtTensorTypeAndShapeInfo* tensor = nullptr;
            ONNXTensorElementDataType element = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
            if (runtime->Failed(api->CastTypeInfoToTensorInfo(type, &tensor)).empty() && tensor) {
                runtime->Drop(api->GetTensorElementType(tensor, &element));
            }
            api->ReleaseTypeInfo(type);
            out->input_types.push_back(element);
        }
        if (failed.empty()) {
            failed = runtime->Failed(api->SessionGetOutputCount(out->session, &count));
        }
        for (size_t i = 0; failed.empty() && i < count; ++i) {
            char* name = nullptr;
            failed = runtime->Failed(api->SessionGetOutputName(out->session, i, runtime->allocator, &name));
            if (failed.empty()) {
                out->outputs.emplace_back(name);
                runtime->Drop(api->AllocatorFree(runtime->allocator, name));
            }
        }
        if (failed.empty() && (out->outputs.size() < 3 || out->inputs.empty())) {
            failed = "not one of meikiocr's models";
        }
        if (!failed.empty()) {
            if (error) {
                *error = path + ": " + failed;
            }
            return nullptr;
        }
        return out;
    }

    /// A model's answer: its outputs in its own order (labels, boxes, scores), each as numbers.
    struct Answer {
        std::vector<std::vector<double>> outputs;
        [[nodiscard]] const std::vector<double>& At(size_t i) const {
            static const std::vector<double> none;
            return i < outputs.size() ? outputs[i] : none;
        }
    };

    bool Run(std::vector<float>& planes, int width, int height, std::array<int64_t, 2> sizes, Answer& answer, std::string* error) {
        const OrtApi* api = runtime->api;
        std::vector<OrtValue*> values(inputs.size(), nullptr);
        std::string failed;
        const int64_t picture_shape[] = {1, 3, height, width};
        const int64_t sizes_shape[] = {1, 2};
        for (size_t i = 0; failed.empty() && i < inputs.size(); ++i) {
            if (input_types[i] == ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT) {
                failed = runtime->Failed(api->CreateTensorWithDataAsOrtValue(runtime->memory, planes.data(), planes.size() * sizeof(float),
                                                                             picture_shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT,
                                                                             &values[i]));
            } else {
                failed = runtime->Failed(api->CreateTensorWithDataAsOrtValue(runtime->memory, sizes.data(), sizes.size() * sizeof(int64_t),
                                                                             sizes_shape, 2, ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64,
                                                                             &values[i]));
            }
        }
        std::vector<const char*> input_names, output_names;
        for (const std::string& name : inputs) {
            input_names.push_back(name.c_str());
        }
        for (const std::string& name : outputs) {
            output_names.push_back(name.c_str());
        }
        std::vector<OrtValue*> results(outputs.size(), nullptr);
        if (failed.empty()) {
            failed = runtime->Failed(api->Run(session, nullptr, input_names.data(), values.data(), values.size(), output_names.data(),
                                              output_names.size(), results.data()));
        }
        answer.outputs.clear();
        for (OrtValue* result : results) {
            std::vector<double> numbers;
            OrtTensorTypeAndShapeInfo* shape = nullptr;
            if (failed.empty() && result && runtime->Failed(api->GetTensorTypeAndShape(result, &shape)).empty()) {
                ONNXTensorElementDataType element = ONNX_TENSOR_ELEMENT_DATA_TYPE_UNDEFINED;
                size_t count = 0;
                runtime->Drop(api->GetTensorElementType(shape, &element));
                runtime->Drop(api->GetTensorShapeElementCount(shape, &count));
                api->ReleaseTensorTypeAndShapeInfo(shape);
                void* data = nullptr;
                if (count > 0 && runtime->Failed(api->GetTensorMutableData(result, &data)).empty() && data) {
                    numbers.resize(count);
                    for (size_t i = 0; i < count; ++i) {
                        switch (element) {
                        case ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT:
                            numbers[i] = static_cast<const float*>(data)[i];
                            break;
                        case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT64:
                            numbers[i] = static_cast<double>(static_cast<const int64_t*>(data)[i]);
                            break;
                        case ONNX_TENSOR_ELEMENT_DATA_TYPE_INT32:
                            numbers[i] = static_cast<const int32_t*>(data)[i];
                            break;
                        case ONNX_TENSOR_ELEMENT_DATA_TYPE_DOUBLE:
                            numbers[i] = static_cast<const double*>(data)[i];
                            break;
                        default:
                            numbers.clear();
                            i = count;
                            break;
                        }
                    }
                }
            }
            answer.outputs.push_back(std::move(numbers));
            if (result) {
                api->ReleaseValue(result);
            }
        }
        for (OrtValue* value : values) {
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

namespace {

/**
 * The part of `picture` at (left, top) of width by height, made new_width by new_height (between
 * neighbours, as OpenCV's INTER_LINEAR does) in the top left of a black picture of full_width by
 * full_height: its blue, green and red planes, 0 to 1. Blue first: the models were taught on
 * OpenCV's pictures.
 */
std::vector<float> Planes(const Picture& picture, int left, int top, int width, int height, int new_width, int new_height,
                          int full_width, int full_height) {
    const size_t plane = static_cast<size_t>(full_width) * static_cast<size_t>(full_height);
    std::vector<float> out(plane * 3, 0.0f);
    const float step_x = static_cast<float>(width) / static_cast<float>(new_width);
    const float step_y = static_cast<float>(height) / static_cast<float>(new_height);
    std::vector<int> x0(static_cast<size_t>(new_width)), x1(static_cast<size_t>(new_width));
    std::vector<float> share_x(static_cast<size_t>(new_width));
    for (int x = 0; x < new_width; ++x) {
        const float at = std::clamp((static_cast<float>(x) + 0.5f) * step_x - 0.5f, 0.0f, static_cast<float>(width - 1));
        x0[x] = static_cast<int>(at);
        x1[x] = std::min(x0[x] + 1, width - 1);
        share_x[x] = at - static_cast<float>(x0[x]);
    }
    for (int y = 0; y < new_height; ++y) {
        const float at = std::clamp((static_cast<float>(y) + 0.5f) * step_y - 0.5f, 0.0f, static_cast<float>(height - 1));
        const int y0 = static_cast<int>(at);
        const int y1 = std::min(y0 + 1, height - 1);
        const float share_y = at - static_cast<float>(y0);
        const size_t to = static_cast<size_t>(y) * static_cast<size_t>(full_width);
        for (int x = 0; x < new_width; ++x) {
            const uint32_t a = picture.At(left + x0[x], top + y0);
            const uint32_t b = picture.At(left + x1[x], top + y0);
            const uint32_t c = picture.At(left + x0[x], top + y1);
            const uint32_t d = picture.At(left + x1[x], top + y1);
            const float sx = share_x[x];
            for (int channel = 0; channel < 3; ++channel) {
                const int shift = channel * 8;
                const float upper = static_cast<float>((a >> shift) & 0xFF) * (1 - sx) + static_cast<float>((b >> shift) & 0xFF) * sx;
                const float lower = static_cast<float>((c >> shift) & 0xFF) * (1 - sx) + static_cast<float>((d >> shift) & 0xFF) * sx;
                out[static_cast<size_t>(channel) * plane + to + static_cast<size_t>(x)] = (upper * (1 - share_y) + lower * share_y) / 255.0f;
            }
        }
    }
    return out;
}

struct Candidate {
    Glyph glyph;
    float confidence{};
    int from{}, to{};
};

/// What the model could not name is a gap; nothing for no character.
char32_t Character(double label) {
    const auto point = static_cast<int64_t>(label);
    if (point <= 0 || point > 0x10FFFF || (point >= 0xD800 && point <= 0xDFFF)) {
        return 0;
    }
    if (point == 0xFFFD) {
        return U' ';
    }
    return static_cast<char32_t>(point);
}

/// Of characters that lie over one another, the surest; then in the order they are read.
bool Chosen(std::vector<Candidate>& candidates, bool upright, Line& out) {
    if (candidates.empty()) {
        return false;
    }
    for (Candidate& candidate : candidates) {
        if (IsPunctuation(candidate.glyph.code)) {
            candidate.confidence *= PunctuationFactor;
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) { return a.confidence > b.confidence; });
    std::vector<Candidate> accepted;
    for (const Candidate& candidate : candidates) {
        const float length = static_cast<float>(candidate.to - candidate.from) + Epsilon;
        bool covered = false;
        for (const Candidate& other : accepted) {
            if (candidate.from >= other.to || other.from >= candidate.to) {
                continue;
            }
            const int shared = std::max(0, std::min(candidate.to, other.to) - std::max(candidate.from, other.from));
            if (static_cast<float>(shared) / std::min(length, static_cast<float>(other.to - other.from) + Epsilon) > Overlap) {
                covered = true;
                break;
            }
        }
        if (!covered) {
            accepted.push_back(candidate);
        }
    }
    std::stable_sort(accepted.begin(), accepted.end(), [](const Candidate& a, const Candidate& b) { return a.from < b.from; });
    out.glyphs.clear();
    out.upright = upright;
    for (const Candidate& candidate : accepted) {
        out.glyphs.push_back(candidate.glyph);
    }
    for (const auto& [wrong, right] : Swapped) {
        for (size_t i = 0; i + 1 < out.glyphs.size(); ++i) {
            if (out.glyphs[i].code == wrong[0] && out.glyphs[i + 1].code == wrong[1]) {
                out.glyphs[i].code = right[0];
                out.glyphs[i + 1].code = right[1];
                break;
            }
        }
    }
    return true;
}

} // namespace

std::u32string Line::Text() const {
    std::u32string out;
    for (const Glyph& glyph : glyphs) {
        out.push_back(glyph.code);
    }
    return out;
}

std::string Utf8(const std::u32string& text) {
    std::string out;
    for (char32_t c : text) {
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
    return out;
}

std::u32string Utf32(const std::string& text) {
    std::u32string out;
    for (size_t i = 0; i < text.size();) {
        const auto lead = static_cast<unsigned char>(text[i]);
        int more = lead < 0x80 ? 0 : (lead >> 5) == 0x6 ? 1 : (lead >> 4) == 0xE ? 2 : (lead >> 3) == 0x1E ? 3 : -1;
        if (more < 0 || i + static_cast<size_t>(more) >= text.size() + (more == 0 ? 1 : 0)) {
            ++i;
            continue;
        }
        char32_t c = more == 0 ? lead : more == 1 ? (lead & 0x1F) : more == 2 ? (lead & 0x0F) : (lead & 0x07);
        bool ok = true;
        for (int k = 1; k <= more; ++k) {
            const auto next = static_cast<unsigned char>(text[i + static_cast<size_t>(k)]);
            if ((next & 0xC0) != 0x80) {
                ok = false;
                break;
            }
            c = (c << 6) | (next & 0x3F);
        }
        if (ok) {
            out.push_back(c);
            i += static_cast<size_t>(more) + 1;
        } else {
            ++i;
        }
    }
    return out;
}

void ShareBox(const std::u32string& text, double left, double top, double right, double bottom, bool upright,
              float confidence, std::vector<Glyph>& out) {
    std::u32string kept;
    for (char32_t c : text) {
        if (c != U' ' && c != U'\u3000' && c != U'\t' && c != U'\n' && c != U'\r') {
            kept.push_back(c);
        }
    }
    if (kept.empty()) {
        return;
    }
    const double share = static_cast<double>(kept.size());
    for (size_t i = 0; i < kept.size(); ++i) {
        double l = left, t = top, r = right, b = bottom;
        if (upright) {
            t = top + (bottom - top) * static_cast<double>(i) / share;
            b = top + (bottom - top) * static_cast<double>(i + 1) / share;
        } else {
            l = left + (right - left) * static_cast<double>(i) / share;
            r = left + (right - left) * static_cast<double>(i + 1) / share;
        }
        Glyph glyph;
        glyph.code = kept[i];
        glyph.left = static_cast<int>(l);
        glyph.top = static_cast<int>(t);
        glyph.right = std::max(glyph.left + 1, static_cast<int>(r));
        glyph.bottom = std::max(glyph.top + 1, static_cast<int>(b));
        glyph.confidence = confidence;
        out.push_back(glyph);
    }
}

// ---- The engine ----

MeikiOcr::MeikiOcr() = default;
MeikiOcr::~MeikiOcr() = default;

const char* MeikiOcr::RuntimeFile() {
#ifdef _WIN32
    return "onnxruntime.dll";
#elif defined(__APPLE__)
    return "libonnxruntime.dylib";
#else
    return "libonnxruntime.so";
#endif
}

bool MeikiOcr::RuntimeLoads(const std::string& folder, std::string* error, const std::string& runtime) {
    return Runtime::Load(runtime.empty() ? Join(folder, RuntimeFile()) : runtime, error) != nullptr;
}

std::unique_ptr<MeikiOcr> MeikiOcr::Open(const std::string& folder, std::string* error, int threads) {
    // A runtime named by the environment is taken first (tests, and a system that has its own).
    const char* own = std::getenv("READER_OCR_RUNTIME");
    std::shared_ptr<Runtime> runtime = Runtime::Load(own && *own ? std::string(own) : Join(folder, RuntimeFile()), error);
    if (!runtime) {
        return nullptr;
    }
    std::unique_ptr<MeikiOcr> engine(new MeikiOcr());
    engine->runtime = runtime;
    engine->folder = folder;
    engine->threads = std::max(1, threads);
    engine->detector = Session::Open(runtime, Join(folder, "detect.onnx"), engine->threads, error);
    if (!engine->detector) {
        return nullptr;
    }
    engine->reader = Session::Open(runtime, Join(folder, "read.onnx"), engine->threads, error);
    if (!engine->reader) {
        return nullptr;
    }
    return engine;
}


std::vector<std::array<int, 4>> MeikiOcr::Detect(const Picture& picture, std::string* error) {
    std::vector<std::array<int, 4>> found;
    if (picture.width <= 0 || picture.height <= 0 || !picture.pixels) {
        return found;
    }
    const float scale = std::min(static_cast<float>(DetectWidth) / static_cast<float>(picture.width),
                                 static_cast<float>(DetectHeight) / static_cast<float>(picture.height));
    const int width = std::max(1, static_cast<int>(static_cast<float>(picture.width) * scale));
    const int height = std::max(1, static_cast<int>(static_cast<float>(picture.height) * scale));
    std::vector<float> input = Planes(picture, 0, 0, picture.width, picture.height, width, height, DetectWidth, DetectHeight);
    Session::Answer answer;
    if (!detector->Run(input, DetectWidth, DetectHeight,
                       {static_cast<int64_t>(static_cast<float>(DetectWidth) / scale), static_cast<int64_t>(static_cast<float>(DetectHeight) / scale)},
                       answer, error)) {
        return found;
    }
    const std::vector<double>& boxes = answer.At(1);
    const std::vector<double>& scores = answer.At(2);
    for (size_t i = 0; i < scores.size() && i * 4 + 3 < boxes.size(); ++i) {
        if (scores[i] <= DetectThreshold) {
            continue;
        }
        auto fit = [](double value, int most) { return static_cast<int>(std::clamp(value, 0.0, static_cast<double>(most))); };
        found.push_back({fit(boxes[i * 4], picture.width), fit(boxes[i * 4 + 1], picture.height), fit(boxes[i * 4 + 2], picture.width),
                         fit(boxes[i * 4 + 3], picture.height)});
    }
    std::stable_sort(found.begin(), found.end(), [](const auto& a, const auto& b) { return a[1] < b[1]; });
    return found;
}

bool MeikiOcr::ReadLine(const Picture& picture, const std::array<int, 4>& box, Line& out, std::string* error) {
    const int width = box[2] - box[0];
    const int height = box[3] - box[1];
    int new_height = ReadHeight;
    int new_width = static_cast<int>(std::lround(static_cast<float>(width) * (static_cast<float>(ReadHeight) / static_cast<float>(height))));
    if (new_width > ReadWidth) {
        new_height = static_cast<int>(std::lround(static_cast<float>(new_height) * (static_cast<float>(ReadWidth) / static_cast<float>(new_width))));
        new_width = ReadWidth;
    }
    if (new_width < 1 || new_height < 1) {
        return false;
    }
    std::vector<float> input = Planes(picture, box[0], box[1], width, height, new_width, new_height, ReadWidth, ReadHeight);
    Session::Answer answer;
    if (!reader->Run(input, ReadWidth, ReadHeight, {ReadWidth, ReadHeight}, answer, error)) {
        return false;
    }
    const std::vector<double>& labels = answer.At(0);
    const std::vector<double>& boxes = answer.At(1);
    const std::vector<double>& scores = answer.At(2);
    std::vector<Candidate> candidates;
    for (size_t i = 0; i < scores.size() && i < labels.size() && i * 4 + 3 < boxes.size(); ++i) {
        if (scores[i] < ReadThreshold) {
            continue;
        }
        auto x1 = static_cast<float>(boxes[i * 4]);
        auto x2 = static_cast<float>(boxes[i * 4 + 2]);
        if (x1 >= static_cast<float>(new_width)) {
            continue;
        }
        x1 = std::min(x1, static_cast<float>(new_width));
        x2 = std::min(x2, static_cast<float>(new_width));
        const int left = box[0] + static_cast<int>(x1 / static_cast<float>(new_width) * static_cast<float>(width));
        const int right = box[0] + static_cast<int>(x2 / static_cast<float>(new_width) * static_cast<float>(width));
        const int top = box[1] + static_cast<int>(static_cast<float>(boxes[i * 4 + 1]) / ReadHeight * static_cast<float>(height));
        const int bottom = box[1] + static_cast<int>(static_cast<float>(boxes[i * 4 + 3]) / ReadHeight * static_cast<float>(height));
        const char32_t code = Character(labels[i]);
        if (!code) {
            continue;
        }
        const auto score = static_cast<float>(scores[i]);
        candidates.push_back({Glyph{code, left, top, right, bottom, score}, score, left, right});
    }
    return Chosen(candidates, false, out);
}

bool MeikiOcr::ReadUprightLine(const Picture& picture, const std::array<int, 4>& box, Line& out, std::string* error) {
    if (!upright) {
        upright = Session::Open(runtime, Join(folder, "read-upright.onnx"), threads, error);
        if (!upright) {
            return false;
        }
    }
    const int width = box[2] - box[0];
    const int height = box[3] - box[1];
    const float scale = static_cast<float>(UprightWidth) / static_cast<float>(width);
    const float scaled = static_cast<float>(height) * scale;
    // A column longer than the model takes is read in parts that overlap.
    std::vector<float> starts;
    float part = 0;
    int most = 0;
    if (scaled > UprightHeight) {
        most = UprightContent;
        part = UprightContent / scale;
        const float stride = (UprightContent - UprightOverlap) / scale;
        for (auto at = static_cast<float>(box[1]); at + part < static_cast<float>(box[3]); at += stride) {
            starts.push_back(at);
        }
        const float last = static_cast<float>(box[3]) - part;
        if (starts.empty() || last > starts.back() + 1.0f) {
            starts.push_back(last);
        }
    } else {
        most = UprightHeight;
        part = static_cast<float>(height);
        starts.push_back(static_cast<float>(box[1]));
    }
    std::vector<Candidate> candidates;
    for (float start : starts) {
        const int top = static_cast<int>(std::lround(start));
        const int bottom = std::min(static_cast<int>(std::lround(start + part)), box[3]);
        const int part_height = bottom - top;
        if (part_height <= 0) {
            continue;
        }
        const int new_height = std::max(1, std::min(static_cast<int>(std::lround(static_cast<float>(part_height) * scale)), most));
        std::vector<float> input = Planes(picture, box[0], top, width, part_height, UprightWidth, new_height, UprightWidth, UprightHeight);
        Session::Answer answer;
        if (!upright->Run(input, UprightWidth, UprightHeight, {UprightWidth, UprightHeight}, answer, error)) {
            return false;
        }
        const std::vector<double>& labels = answer.At(0);
        const std::vector<double>& boxes = answer.At(1);
        const std::vector<double>& scores = answer.At(2);
        for (size_t i = 0; i < scores.size() && i < labels.size() && i * 4 + 3 < boxes.size(); ++i) {
            if (scores[i] < ReadThreshold) {
                continue;
            }
            auto y1 = static_cast<float>(boxes[i * 4 + 1]);
            auto y2 = static_cast<float>(boxes[i * 4 + 3]);
            if (y1 >= static_cast<float>(new_height)) {
                continue;
            }
            y1 = std::min(y1, static_cast<float>(new_height));
            y2 = std::min(y2, static_cast<float>(new_height));
            const int left = box[0] + static_cast<int>(static_cast<float>(boxes[i * 4]) / UprightWidth * static_cast<float>(width));
            const int right = box[0] + static_cast<int>(static_cast<float>(boxes[i * 4 + 2]) / UprightWidth * static_cast<float>(width));
            const int glyph_top = top + static_cast<int>(y1 / static_cast<float>(new_height) * static_cast<float>(part_height));
            const int glyph_bottom = top + static_cast<int>(y2 / static_cast<float>(new_height) * static_cast<float>(part_height));
            if (glyph_bottom <= glyph_top) {
                continue;
            }
            const char32_t code = Character(labels[i]);
            if (!code) {
                continue;
            }
            const auto score = static_cast<float>(scores[i]);
            candidates.push_back({Glyph{code, left, glyph_top, right, glyph_bottom, score}, score, glyph_top, glyph_bottom});
        }
    }
    return Chosen(candidates, true, out);
}

std::vector<Line> MeikiOcr::Read(const Picture& picture, std::string* error) {
    std::vector<Line> out;
    std::string failed;
    for (const auto& box : Detect(picture, &failed)) {
        const int width = box[2] - box[0];
        const int height = box[3] - box[1];
        if (width <= 0 || height <= 0) {
            continue;
        }
        Line line;
        const bool read = height > width ? ReadUprightLine(picture, box, line, &failed)
                                         : ReadLine(picture, box, line, &failed);
        if (!failed.empty()) {
            break;
        }
        if (read && !line.glyphs.empty()) {
            out.push_back(std::move(line));
        }
    }
    if (!failed.empty()) {
        if (error) {
            *error = failed;
        }
        out.clear();
    }
    return out;
}

} // namespace Ocr
