// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-FileCopyrightText: vita-vn-ocr contributors (https://github.com/bee-san/vita-vn-ocr)
// SPDX-License-Identifier: GPL-3.0-or-later

#include "vocr_ocr.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

#include "meiki_ocr.h"
#include "ort_runtime.h"
#include "textspot.h"
#include "vocr_reader.h"

namespace Ocr {

namespace {

/// The grey of `picture` ((77 R + 150 G + 29 B) >> 8, as VOCR's own), made `width` by `height`
/// by the mean of the pixels each new one covers.
std::vector<uint8_t> GreyAt(const Picture& picture, int width, int height) {
    std::vector<uint8_t> grey(static_cast<size_t>(picture.width) * picture.height);
    for (int y = 0; y < picture.height; ++y) {
        for (int x = 0; x < picture.width; ++x) {
            const uint32_t p = picture.At(x, y);
            const uint32_t r = (p >> 16) & 0xFF, g = (p >> 8) & 0xFF, b = p & 0xFF;
            grey[static_cast<size_t>(y) * picture.width + x] = static_cast<uint8_t>((77 * r + 150 * g + 29 * b) >> 8);
        }
    }
    if (width == picture.width && height == picture.height) {
        return grey;
    }
    std::vector<uint8_t> out(static_cast<size_t>(width) * height);
    const double sx = static_cast<double>(picture.width) / width;
    const double sy = static_cast<double>(picture.height) / height;
    for (int y = 0; y < height; ++y) {
        const int y0 = static_cast<int>(std::floor(y * sy));
        const int y1 = std::max(y0 + 1, std::min(picture.height, static_cast<int>(std::ceil((y + 1) * sy))));
        for (int x = 0; x < width; ++x) {
            const int x0 = static_cast<int>(std::floor(x * sx));
            const int x1 = std::max(x0 + 1, std::min(picture.width, static_cast<int>(std::ceil((x + 1) * sx))));
            uint32_t sum = 0;
            for (int v = y0; v < y1; ++v) {
                for (int u = x0; u < x1; ++u) {
                    sum += grey[static_cast<size_t>(v) * picture.width + u];
                }
            }
            const uint32_t count = static_cast<uint32_t>((y1 - y0) * (x1 - x0));
            out[static_cast<size_t>(y) * width + x] = static_cast<uint8_t>((sum + count / 2) / count);
        }
    }
    return out;
}

} // namespace

Vocr::Vocr() = default;
Vocr::~Vocr() = default;

std::unique_ptr<Vocr> Vocr::Open(const std::string& folder, std::string* error, int threads) {
    // A runtime named by the environment is taken first, as meikiocr's is.
    const char* own = std::getenv("READER_OCR_RUNTIME");
    std::shared_ptr<Runtime> runtime = Runtime::Load(own && *own ? std::string(own) : Join(folder, MeikiOcr::RuntimeFile()), error);
    if (!runtime) {
        return nullptr;
    }
    std::unique_ptr<Vocr> engine(new Vocr());
    engine->runtime = runtime;
    engine->spotter = Spotter::Open(runtime, Join(folder, SpotterFile), std::max(1, threads), error);
    if (!engine->spotter) {
        return nullptr;
    }
    engine->reader = VocrReader::Open(runtime, Join(folder, ReaderFile), std::max(1, threads), error);
    if (!engine->reader) {
        return nullptr;
    }
    return engine;
}

std::vector<Line> Vocr::Read(const Picture& picture, std::string* error) {
    std::vector<Line> out;
    if (picture.width <= 0 || picture.height <= 0 || !picture.pixels) {
        return out;
    }
    const int frame_width = picture.frame_width > 0 ? picture.frame_width : picture.width;
    const int frame_height = picture.frame_height > 0 ? picture.frame_height : picture.height;
    const double fit = std::min({1.0, static_cast<double>(FitWidth) / frame_width, static_cast<double>(FitHeight) / frame_height});
    const int width = std::clamp(static_cast<int>(std::lround(picture.width * fit)), 1, Spotter::MaxSide);
    const int height = std::clamp(static_cast<int>(std::lround(picture.height * fit)), 1, Spotter::MaxSide);
    const std::vector<uint8_t> grey = GreyAt(picture, width, height);
    const int scale = spotter->ScaleOf(static_cast<int>(std::lround(frame_width * fit)), static_cast<int>(std::lround(frame_height * fit)));
    std::vector<Spotter::Box> boxes;
    std::string failed;
    if (!spotter->Spot(grey, width, height, scale, boxes, &failed)) {
        if (error) {
            *error = failed;
        }
        return out;
    }
    // Back to the picture's pixels.
    const double kx = static_cast<double>(picture.width) / width;
    const double ky = static_cast<double>(picture.height) / height;
    std::vector<uint8_t> cut;
    for (const Spotter::Box& box : boxes) {
        if (box.vertical) {
            continue;
        }
        cut.resize(static_cast<size_t>(box.w) * box.h);
        for (int y = 0; y < box.h; ++y) {
            std::copy_n(grey.data() + static_cast<size_t>(box.y + y) * width + box.x, box.w, cut.data() + static_cast<size_t>(y) * box.w);
        }
        Line line;
        if (!reader->ReadGrey(cut, box.w, box.h, box.dark, line, &failed)) {
            if (!failed.empty()) {
                break;
            }
            continue;
        }
        if (line.glyphs.empty()) {
            continue;
        }
        for (Glyph& g : line.glyphs) {
            g.left = static_cast<int>(std::floor((box.x + g.left) * kx));
            g.right = std::max(g.left + 1, static_cast<int>(std::ceil((box.x + g.right) * kx)));
            g.top = static_cast<int>(std::floor((box.y + g.top) * ky));
            g.bottom = std::max(g.top + 1, static_cast<int>(std::ceil((box.y + g.bottom) * ky)));
        }
        out.push_back(std::move(line));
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
