// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "screen_ai.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <mutex>

#include "native_library.h"
#include "proto_wire.h"

namespace Ocr {

namespace {

// Skia's bitmap as the library takes it (SkBitmap of the Chrome it was built with).
struct SkColorInfo {
    void* color_space;
    int32_t color_type;
    int32_t alpha_type;
};
struct SkISize {
    int32_t width, height;
};
struct SkImageInfo {
    SkColorInfo color;
    SkISize size;
};
struct SkPixmap {
    void* pixels;
    size_t row_bytes;
    SkImageInfo info;
};
struct SkBitmap {
    void* pixel_ref;
    SkPixmap pixmap;
    uint32_t flags;
};

constexpr int32_t RgbaColour = 4; // kRGBA_8888_SkColorType
constexpr int32_t Opaque = 1;     // kOpaque_SkAlphaType
constexpr int64_t TopToBottom = 3; // chrome_screen_ai.Direction

using SizeCallback = uint32_t (*)(const char*);
using ContentCallback = void (*)(const char*, uint32_t, char*);
using SetFileFunctions = void (*)(SizeCallback, ContentCallback);
using InitOcr = bool (*)();
using SetLightMode = void (*)(bool);
using PerformOcr = char* (*)(const SkBitmap*, uint32_t*);
using FreeArray = void (*)(char*);
using MaxDimension = uint32_t (*)();

struct Library {
    std::string folder;
    PerformOcr perform{};
    FreeArray release{};
    uint32_t max_side{};
};

std::mutex lock;
Library* loaded{};
std::string folder_for_callbacks;

std::string ModelPath(const char* relative) {
    std::string path = folder_for_callbacks;
#ifdef _WIN32
    path += '\\';
#else
    path += '/';
#endif
    // The library names its files from its folder, with a leading slash on Linux.
    while (*relative == '/' || *relative == '\\') {
        ++relative;
    }
    path += relative;
    return path;
}

FILE* OpenModel(const char* relative) {
#ifdef _WIN32
    return _wfopen(Native::WidePath(ModelPath(relative)).c_str(), L"rb");
#else
    return std::fopen(ModelPath(relative).c_str(), "rb");
#endif
}

uint32_t FileSize(const char* relative) {
    FILE* file = OpenModel(relative);
    if (!file) {
        return 0;
    }
    std::fseek(file, 0, SEEK_END);
    const long size = std::ftell(file);
    std::fclose(file);
    return size > 0 ? static_cast<uint32_t>(size) : 0;
}

void FileContent(const char* relative, uint32_t size, char* buffer) {
    FILE* file = OpenModel(relative);
    if (!file) {
        return;
    }
    const size_t got = std::fread(buffer, 1, size, file);
    (void)got;
    std::fclose(file);
}

/// The axis-aligned bounds of chrome_screen_ai.Rect `rect`: x, y its first corner, the box turned
/// by `angle` degrees about it.
void Bounds(const Proto::Reader& rect, double scale, double& left, double& top, double& right, double& bottom) {
    const double x = static_cast<double>(static_cast<int32_t>(rect.Int(1)));
    const double y = static_cast<double>(static_cast<int32_t>(rect.Int(2)));
    const double w = static_cast<double>(static_cast<int32_t>(rect.Int(3)));
    const double h = static_cast<double>(static_cast<int32_t>(rect.Int(4)));
    const double angle = rect.Float(5) * 3.14159265358979323846 / 180.0;
    const double c = std::cos(angle), s = std::sin(angle);
    const double xs[4] = {x, x + w * c, x + w * c - h * s, x - h * s};
    const double ys[4] = {y, y + w * s, y + w * s + h * c, y + h * c};
    left = *std::min_element(xs, xs + 4) / scale;
    right = *std::max_element(xs, xs + 4) / scale;
    top = *std::min_element(ys, ys + 4) / scale;
    bottom = *std::max_element(ys, ys + 4) / scale;
}

} // namespace

const char* ScreenAi::LibraryFile() {
#ifdef _WIN32
    return "chrome_screen_ai.dll";
#else
    return "libchromescreenai.so";
#endif
}

std::unique_ptr<ScreenAi> ScreenAi::Open(const std::string& folder, std::string* error) {
    std::lock_guard guard(lock);
    if (loaded && loaded->folder != folder) {
        if (error) {
            *error = "Screen AI was loaded from another folder: start Furoshiki again";
        }
        return nullptr;
    }
    if (!loaded) {
        std::string path = folder;
#ifdef _WIN32
        path += '\\';
#else
        path += '/';
#endif
        path += LibraryFile();
        // Off Windows the library names one function of Chrome's (its threaded logging), which
        // reading never calls: it is bound only if called.
        void* library = Native::Open(path, "Screen AI", error, true);
        if (!library) {
            return nullptr;
        }
        auto set_files = Native::Symbol<SetFileFunctions>(library, "SetFileContentFunctions");
        auto init = Native::Symbol<InitOcr>(library, "InitOCRUsingCallback");
        auto light = Native::Symbol<SetLightMode>(library, "SetOCRLightMode");
        auto perform = Native::Symbol<PerformOcr>(library, "PerformOCR");
        auto release = Native::Symbol<FreeArray>(library, "FreeLibraryAllocatedCharArray");
        auto max_side = Native::Symbol<MaxDimension>(library, "GetMaxImageDimension");
        if (!set_files || !init || !perform || !release) {
            if (error) {
                *error = "this Screen AI library is not the one Furoshiki knows";
            }
            return nullptr;
        }
        folder_for_callbacks = folder;
        set_files(&FileSize, &FileContent);
        if (!init()) {
            if (error) {
                *error = "Screen AI didn't start: its model files may be incomplete";
            }
            return nullptr;
        }
        if (light) {
            light(false);
        }
        loaded = new Library{folder, perform, release, max_side ? max_side() : 0};
    }
    auto engine = std::unique_ptr<ScreenAi>(new ScreenAi());
    engine->max_side = loaded->max_side;
    return engine;
}

std::vector<Line> ScreenAi::Read(const Picture& picture, std::string* error) {
    if (picture.width <= 0 || picture.height <= 0 || !loaded) {
        return {};
    }
    // RGBA bytes, made smaller where the picture is larger than the library takes.
    double scale = 1.0;
    if (max_side > 0 && static_cast<unsigned>(std::max(picture.width, picture.height)) > max_side) {
        scale = static_cast<double>(max_side) / std::max(picture.width, picture.height);
    }
    const int width = std::max(1, static_cast<int>(picture.width * scale));
    const int height = std::max(1, static_cast<int>(picture.height * scale));
    std::vector<uint8_t> rgba(static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
    for (int y = 0; y < height; ++y) {
        const int sy = std::min(picture.height - 1, static_cast<int>(y / scale));
        for (int x = 0; x < width; ++x) {
            const uint32_t p = picture.At(std::min(picture.width - 1, static_cast<int>(x / scale)), sy);
            uint8_t* out = &rgba[(static_cast<size_t>(y) * static_cast<size_t>(width) + static_cast<size_t>(x)) * 4];
            out[0] = static_cast<uint8_t>(p >> 16);
            out[1] = static_cast<uint8_t>(p >> 8);
            out[2] = static_cast<uint8_t>(p);
            out[3] = 0xFF;
        }
    }
    SkBitmap bitmap{};
    bitmap.pixmap.pixels = rgba.data();
    bitmap.pixmap.row_bytes = static_cast<size_t>(width) * 4;
    bitmap.pixmap.info.color.color_type = RgbaColour;
    bitmap.pixmap.info.color.alpha_type = Opaque;
    bitmap.pixmap.info.size = {width, height};
    uint32_t length = 0;
    char* answer = loaded->perform(&bitmap, &length);
    if (!answer) {
        if (error) {
            *error = "Screen AI couldn't read the picture";
        }
        return {};
    }
    const std::string bytes(answer, length);
    loaded->release(answer);
    return Lines(bytes, scale, error);
}

std::vector<Line> ScreenAi::Lines(const std::string& answer, double scale, std::string* error) {
    std::vector<Line> out;
    const Proto::Reader annotation(answer);
    if (!annotation.Ok()) {
        if (error) {
            *error = "Screen AI's answer could not be read";
        }
        return out;
    }
    for (std::string_view line_bytes : annotation.All(2)) {
        const Proto::Reader line(line_bytes);
        Line made;
        made.upright = line.Int(7) == TopToBottom;
        for (std::string_view word_bytes : line.All(1)) {
            const Proto::Reader word(word_bytes);
            const auto symbols = word.All(1);
            if (symbols.empty()) {
                double l, t, r, b;
                Bounds(Proto::Reader(word.Bytes(2)), scale, l, t, r, b);
                ShareBox(Utf32(std::string(word.Bytes(3))), l, t, r, b, made.upright, word.Float(15), made.glyphs);
                continue;
            }
            for (std::string_view symbol_bytes : symbols) {
                const Proto::Reader symbol(symbol_bytes);
                double l, t, r, b;
                Bounds(Proto::Reader(symbol.Bytes(1)), scale, l, t, r, b);
                ShareBox(Utf32(std::string(symbol.Bytes(2))), l, t, r, b, made.upright, symbol.Float(3), made.glyphs);
            }
        }
        if (!made.glyphs.empty()) {
            out.push_back(std::move(made));
        }
    }
    std::stable_sort(out.begin(), out.end(), [](const Line& a, const Line& b) {
        if (a.upright && b.upright) {
            return a.glyphs.front().right > b.glyphs.front().right;
        }
        return a.glyphs.front().top < b.glyphs.front().top;
    });
    return out;
}

} // namespace Ocr
