// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "google_lens.h"

#include <algorithm>
#include <cmath>
#include <random>

#include "proto_wire.h"

namespace Ocr {

namespace {

constexpr uint64_t PlatformWeb = 3;
constexpr uint64_t SurfaceChromium = 4;
constexpr uint64_t AutoFilter = 7;
constexpr int64_t TopToBottom = 2;

std::string RandomBytes(size_t count) {
    static std::random_device device;
    std::string out(count, '\0');
    for (char& c : out) {
        c = static_cast<char>(device() & 0xFF);
    }
    return out;
}

} // namespace

std::string GoogleLens::Request(const std::string& png, int width, int height, const std::string& random) {
    uint64_t id = 0;
    for (size_t i = 0; i < 8 && i < random.size(); ++i) {
        id |= static_cast<uint64_t>(static_cast<uint8_t>(random[i])) << (8 * i);
    }
    Proto::Writer request_id;
    request_id.Varint(1, id).Bytes(4, random.size() >= 24 ? std::string_view(random).substr(8, 16) : std::string_view(random));
    Proto::Writer locale;
    locale.Bytes(1, "ja").Bytes(2, "Asia/Tokyo");
    Proto::Writer filter;
    filter.Varint(1, AutoFilter);
    Proto::Writer filters;
    filters.Message(1, filter);
    Proto::Writer client;
    client.Varint(1, PlatformWeb).Varint(2, SurfaceChromium).Message(4, locale).Message(17, filters);
    Proto::Writer context;
    context.Message(3, request_id).Message(4, client);
    Proto::Writer payload;
    payload.Bytes(1, png);
    Proto::Writer metadata;
    metadata.Varint(1, static_cast<uint64_t>(width)).Varint(2, static_cast<uint64_t>(height));
    Proto::Writer image;
    image.Message(1, payload).Message(3, metadata);
    Proto::Writer objects;
    objects.Message(1, context).Message(3, image);
    Proto::Writer whole;
    whole.Message(1, objects);
    return whole.Data();
}

std::vector<Line> GoogleLens::Lines(const std::string& answer, int width, int height, std::string* error) {
    std::vector<Line> out;
    const Proto::Reader response(answer);
    if (!response.Ok()) {
        if (error) {
            *error = "Google Lens's answer could not be read";
        }
        return out;
    }
    const Proto::Reader objects(response.Bytes(2));
    const Proto::Reader text(objects.Bytes(3));
    const Proto::Reader layout(text.Bytes(1));
    for (std::string_view paragraph_bytes : layout.All(1)) {
        const Proto::Reader paragraph(paragraph_bytes);
        const bool upright = paragraph.Int(4) == TopToBottom;
        for (std::string_view line_bytes : paragraph.All(2)) {
            const Proto::Reader line(line_bytes);
            Line made;
            made.upright = upright;
            for (std::string_view word_bytes : line.All(1)) {
                const Proto::Reader word(word_bytes);
                const Proto::Reader geometry(word.Bytes(4));
                if (!geometry.Has(1)) {
                    continue;
                }
                const Proto::Reader box(geometry.Bytes(1));
                const double cx = box.Float(1) * width, cy = box.Float(2) * height;
                const double w = box.Float(3) * width, h = box.Float(4) * height;
                ShareBox(Utf32(std::string(word.Bytes(2))), cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, upright, 1.0f,
                         made.glyphs);
            }
            if (!made.glyphs.empty()) {
                out.push_back(std::move(made));
            }
        }
    }
    return out;
}

std::vector<Line> GoogleLens::Read(const Picture& picture, std::string* error) {
    if (picture.width <= 0 || picture.height <= 0) {
        return {};
    }
    // A picture larger than Lens takes is sent smaller, and the boxes made large again.
    const double area = static_cast<double>(picture.width) * picture.height;
    const double scale = area > LargestArea ? std::sqrt(LargestArea / area) : 1.0;
    std::vector<uint32_t> smaller;
    Picture sent = picture;
    if (scale < 1.0) {
        sent.width = std::max(1, static_cast<int>(picture.width * scale));
        sent.height = std::max(1, static_cast<int>(picture.height * scale));
        smaller.resize(static_cast<size_t>(sent.width) * static_cast<size_t>(sent.height));
        for (int y = 0; y < sent.height; ++y) {
            for (int x = 0; x < sent.width; ++x) {
                smaller[static_cast<size_t>(y) * static_cast<size_t>(sent.width) + static_cast<size_t>(x)] =
                    picture.At(std::min(picture.width - 1, static_cast<int>(x / scale)), std::min(picture.height - 1, static_cast<int>(y / scale)));
            }
        }
        sent.pixels = smaller.data();
        sent.stride = 0;
    }
    const std::string png = encode(sent);
    if (png.empty()) {
        if (error) {
            *error = "couldn't make the picture for Google Lens";
        }
        return {};
    }
    std::string answer, failed;
    if (!post(Address, Request(png, sent.width, sent.height, RandomBytes(24)), answer, failed)) {
        if (error) {
            *error = failed.empty() ? std::string("Google Lens didn't answer") : failed;
        }
        return {};
    }
    std::vector<Line> lines = Lines(answer, sent.width, sent.height, error);
    if (scale < 1.0) {
        for (Line& line : lines) {
            for (Glyph& glyph : line.glyphs) {
                glyph.left = static_cast<int>(glyph.left / scale);
                glyph.top = static_cast<int>(glyph.top / scale);
                glyph.right = static_cast<int>(glyph.right / scale);
                glyph.bottom = static_cast<int>(glyph.bottom / scale);
            }
        }
    }
    return lines;
}

} // namespace Ocr
