// SPDX-FileCopyrightText: PCSX2 Reader fork contributors
// SPDX-License-Identifier: GPL-3.0+

#include "card_choice.h"

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>

#include "../../../cores/disc_sets.h"

namespace Reader {

namespace {

constexpr ReaderCore::LaterDisc LaterDiscs[] = {
#include "disc_sets.inc"
};

std::filesystem::path PathOf(const std::string& utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

} // namespace

bool CardHasSaves(const std::string& path) {
    const std::filesystem::path card = PathOf(path);
    std::error_code error;
    if (std::filesystem::is_directory(card, error)) {
        // A folder card: its own superblock file starts with an underscore, a save is a folder.
        for (const auto& entry : std::filesystem::directory_iterator(card, error)) {
            if (entry.is_directory(error)) {
                return true;
            }
        }
        return false;
    }
    const std::uintmax_t size = std::filesystem::file_size(card, error);
    std::ifstream file(card, std::ios::binary);
    unsigned char super[0x40];
    if (error || !file.read(reinterpret_cast<char*>(super), sizeof(super)) ||
        std::memcmp(super, "Sony PS2 Memory Card Format ", 28) != 0) {
        return false;
    }
    const auto at = [&super](std::size_t offset, int bytes) {
        std::uint32_t value = 0;
        for (int i = bytes; i-- > 0;) {
            value = value << 8 | super[offset + static_cast<std::size_t>(i)];
        }
        return value;
    };
    const std::uint32_t page = at(0x28, 2), pages_a_cluster = at(0x2A, 2), clusters = at(0x30, 4);
    const std::uint64_t root = std::uint64_t{at(0x34, 4)} + at(0x3C, 4);
    const std::uint64_t pages = std::uint64_t{clusters} * pages_a_cluster;
    if (page == 0 || pages == 0) {
        return false;
    }
    // An image has each page's spare area after it (16 bytes for 512) or leaves them out.
    const std::uint64_t raw = size >= pages * (page + page / 32) ? page + page / 32 : page;
    // The root folder's first entry is the folder itself; its length counts the entries, "." and
    // ".." among them.
    unsigned char length[4];
    file.seekg(static_cast<std::streamoff>(root * pages_a_cluster * raw + 4));
    if (!file.read(reinterpret_cast<char*>(length), sizeof(length))) {
        return false;
    }
    return (length[0] | length[1] << 8 | length[2] << 16 | static_cast<std::uint32_t>(length[3]) << 24) > 2;
}

std::string CardSerialOf(const std::string& saves, std::string_view serial) {
    const std::string first = ReaderCore::FirstDiscOf(LaterDiscs, serial);
    const std::string own(serial);
    return first != own && CardHasSaves(saves + "/" + own + "/card.ps2") ? own : first;
}

} // namespace Reader
