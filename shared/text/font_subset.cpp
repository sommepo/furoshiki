// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "text/font_subset.h"

#include <algorithm>
#include <cstdint>
#include <map>
#include <stdexcept>
#include <vector>

namespace Text {

namespace {

/// A table's bytes. Reading past their end throws: FontSubset then gives nothing.
class Table {
public:
    Table() = default;
    explicit Table(std::string_view bytes_) : bytes(bytes_) {}

    [[nodiscard]] std::uint16_t U16(std::size_t at) const {
        return static_cast<std::uint16_t>(Byte(at) << 8 | Byte(at + 1));
    }
    [[nodiscard]] std::uint32_t U32(std::size_t at) const {
        return static_cast<std::uint32_t>(U16(at)) << 16 | U16(at + 2);
    }
    [[nodiscard]] Table From(std::size_t at) const {
        return Table(Part(at, bytes.size() - std::min(at, bytes.size())));
    }
    [[nodiscard]] std::string_view Part(std::size_t at, std::size_t size) const {
        if (at > bytes.size() || size > bytes.size() - at) {
            throw std::out_of_range("font");
        }
        return bytes.substr(at, size);
    }
    [[nodiscard]] std::size_t Size() const {
        return bytes.size();
    }

private:
    [[nodiscard]] std::uint32_t Byte(std::size_t at) const {
        if (at >= bytes.size()) {
            throw std::out_of_range("font");
        }
        return static_cast<unsigned char>(bytes[at]);
    }
    std::string_view bytes;
};

void Put16(std::string& out, std::uint32_t value) {
    out += static_cast<char>(value >> 8 & 0xFF);
    out += static_cast<char>(value & 0xFF);
}

void Put32(std::string& out, std::uint32_t value) {
    Put16(out, value >> 16);
    Put16(out, value);
}

std::uint32_t Sum(std::string_view bytes) {
    std::uint32_t sum = 0;
    for (std::size_t at = 0; at < bytes.size(); ++at) {
        sum += static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[at])) << (24 - 8 * (at % 4));
    }
    return sum;
}

/// The glyphs of `characters`, by the character map for the basic plane (format 4).
std::set<std::uint32_t> GlyphsOf(const Table& cmap, const std::set<char32_t>& characters) {
    std::set<std::uint32_t> glyphs{0};
    const int maps = cmap.U16(2);
    for (int i = 0; i < maps; ++i) {
        const Table map = cmap.From(cmap.U32(8 + 8 * static_cast<std::size_t>(i)));
        if (map.U16(0) != 4) {
            continue;
        }
        const std::size_t doubled = map.U16(6);
        const std::size_t ends = 14, starts = ends + doubled + 2, deltas = starts + doubled, offsets = deltas + doubled;
        for (const char32_t character : characters) {
            for (std::size_t at = 0; at < doubled && character <= 0xFFFF; at += 2) {
                if (character > map.U16(ends + at)) {
                    continue;
                }
                const std::uint32_t start = map.U16(starts + at);
                if (character >= start) {
                    const std::uint32_t offset = map.U16(offsets + at);
                    std::uint32_t glyph = character;
                    if (offset != 0) {
                        glyph = map.U16(offsets + at + offset + 2 * (character - start));
                    }
                    if (offset == 0 || glyph != 0) {
                        glyphs.insert((glyph + map.U16(deltas + at)) & 0xFFFF);
                    }
                }
                break;
            }
        }
        return glyphs;
    }
    throw std::out_of_range("no character map");
}

/// The glyphs a coverage table lists, in its order.
std::vector<std::uint32_t> Covered(const Table& coverage) {
    std::vector<std::uint32_t> out;
    const std::size_t count = coverage.U16(2);
    for (std::size_t i = 0; i < count; ++i) {
        if (coverage.U16(0) == 1) {
            out.push_back(coverage.U16(4 + 2 * i));
        } else {
            const std::uint32_t last = coverage.U16(6 + 6 * i);
            for (std::uint32_t glyph = coverage.U16(4 + 6 * i); glyph <= last; ++glyph) {
                out.push_back(glyph);
            }
        }
    }
    return out;
}

/// Adds what stands for a glyph elsewhere: 、 of vertical text for 、. Only one glyph for another.
void AddSubstitutes(const Table& gsub, std::set<std::uint32_t>& glyphs) {
    const Table lookups = gsub.From(gsub.U16(8));
    const std::size_t count = lookups.U16(0);
    for (std::size_t i = 0; i < count; ++i) {
        const Table lookup = lookups.From(lookups.U16(2 + 2 * i));
        const std::size_t parts = lookup.U16(4);
        for (std::size_t part = 0; part < parts; ++part) {
            Table table = lookup.From(lookup.U16(6 + 2 * part));
            std::uint32_t kind = lookup.U16(0);
            if (kind == 7) { // the same behind a longer offset
                kind = table.U16(2);
                table = table.From(table.U32(4));
            }
            if (kind != 1) {
                continue;
            }
            const std::vector<std::uint32_t> covered = Covered(table.From(table.U16(2)));
            for (std::size_t at = 0; at < covered.size(); ++at) {
                if (glyphs.contains(covered[at])) {
                    glyphs.insert(table.U16(0) == 1 ? (covered[at] + table.U16(4)) & 0xFFFF : table.U16(6 + 2 * at));
                }
            }
        }
    }
}

} // namespace

std::string FontSubset(std::string_view font, const std::set<char32_t>& characters) try {
    const Table file(font);
    if (file.U32(0) != 0x00010000) {
        return {};
    }
    std::map<std::string, std::string_view> tables;
    const std::size_t count = file.U16(4);
    for (std::size_t i = 0; i < count; ++i) {
        const std::size_t entry = 12 + 16 * i;
        tables[std::string(file.Part(entry, 4))] = file.Part(file.U32(entry + 8), file.U32(entry + 12));
    }
    for (const char* needed : {"cmap", "glyf", "head", "loca", "maxp"}) {
        if (!tables.contains(needed)) {
            return {};
        }
    }
    const Table glyf(tables["glyf"]), loca(tables["loca"]), head(tables["head"]);
    const std::uint32_t total = Table(tables["maxp"]).U16(4);
    const bool wide = head.U16(50) != 0;
    const auto place = [&](std::uint32_t glyph) -> std::size_t {
        return wide ? loca.U32(4 * static_cast<std::size_t>(glyph)) : 2 * static_cast<std::size_t>(loca.U16(2 * static_cast<std::size_t>(glyph)));
    };

    std::set<std::uint32_t> glyphs = GlyphsOf(Table(tables["cmap"]), characters);
    if (tables.contains("GSUB")) {
        AddSubstitutes(Table(tables["GSUB"]), glyphs);
    }
    // The parts of glyphs that are put together from others.
    std::vector<std::uint32_t> left(glyphs.begin(), glyphs.end());
    while (!left.empty()) {
        const std::uint32_t glyph = left.back();
        left.pop_back();
        if (glyph >= total || place(glyph + 1) <= place(glyph)) {
            continue;
        }
        const Table outline = glyf.From(place(glyph));
        if (outline.U16(0) < 0x8000) {
            continue;
        }
        for (std::size_t at = 10;;) {
            const std::uint32_t flags = outline.U16(at), part = outline.U16(at + 2);
            if (glyphs.insert(part).second) {
                left.push_back(part);
            }
            if ((flags & 0x20) == 0) {
                break;
            }
            at += 4 + ((flags & 1) != 0 ? 4 : 2) + ((flags & 0x08) != 0 ? 2 : (flags & 0x40) != 0 ? 4 : (flags & 0x80) != 0 ? 8 : 0);
        }
    }

    std::string outlines, places;
    for (std::uint32_t glyph = 0; glyph < total; ++glyph) {
        Put32(places, static_cast<std::uint32_t>(outlines.size()));
        if (glyphs.contains(glyph) && place(glyph + 1) > place(glyph)) {
            outlines += glyf.Part(place(glyph), place(glyph + 1) - place(glyph));
            outlines.resize((outlines.size() + 3) / 4 * 4);
        }
    }
    Put32(places, static_cast<std::uint32_t>(outlines.size()));
    std::string header(tables["head"]);
    header.replace(8, 4, 4, '\0'); // the whole file's sum, below
    header[50] = 0;
    header[51] = 1; // places of four bytes
    // Without the glyphs' names, and without the signature of the whole file.
    std::string names;
    if (tables.contains("post")) {
        names = std::string(Table(tables["post"]).Part(0, 32));
        names.replace(0, 4, std::string("\0\3\0\0", 4));
        tables["post"] = names;
    }
    tables.erase("DSIG");
    tables["glyf"] = outlines;
    tables["loca"] = places;
    tables["head"] = header;

    std::string out;
    Put32(out, 0x00010000);
    std::uint32_t power = 1, log = 0;
    for (; power * 2 <= tables.size(); power *= 2) {
        ++log;
    }
    Put16(out, static_cast<std::uint32_t>(tables.size()));
    Put16(out, power * 16);
    Put16(out, log);
    Put16(out, static_cast<std::uint32_t>(tables.size()) * 16 - power * 16);
    std::size_t at = 12 + 16 * tables.size(), head_at = 0;
    for (const auto& [name, bytes] : tables) {
        out += name;
        Put32(out, Sum(bytes));
        Put32(out, static_cast<std::uint32_t>(at));
        Put32(out, static_cast<std::uint32_t>(bytes.size()));
        head_at = name == "head" ? at : head_at;
        at += (bytes.size() + 3) / 4 * 4;
    }
    for (const auto& [name, bytes] : tables) {
        out += bytes;
        out.resize((out.size() + 3) / 4 * 4);
    }
    std::string sum;
    Put32(sum, 0xB1B0AFBA - Sum(out));
    out.replace(head_at + 8, 4, sum);
    return out;
} catch (const std::exception&) {
    return {};
}

} // namespace Text
