// SPDX-FileCopyrightText: melonDS Reader fork contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// A DS game's save file (src/NDSCart_SRAMManager.cpp): read whole or refused, written whole or
// not at all, and tried again after a write that failed. Built by
// tools/reader/build-core.sh melonds-sram-test.

#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "NDSCart_SRAMManager.h"
#include "Platform.h"

namespace fs = std::filesystem;

namespace Platform {
struct Mutex {};
Mutex* Mutex_Create() { return nullptr; }
void Mutex_Free(Mutex*) {}
void Mutex_Lock(Mutex*) {}
void Mutex_Unlock(Mutex*) {}
} // namespace Platform

namespace {
int failures = 0;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        if (!(condition)) {                                                              \
            std::printf("FAILED: %s (line %d)\n", #condition, __LINE__);                 \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

void Put(const fs::path& path, const std::string& bytes) {
    std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

std::string Text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}
} // namespace

int main() {
    using namespace NDSCart_SRAMManager;
    const fs::path root = fs::temp_directory_path() /
                          ("melonds-sram-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root / "saves");
    const fs::path a = root / "saves" / "a.sav", b = root / "saves" / "b.sav";
    std::vector<u8> game(8192, 1), next(512, 9);
    const auto start = [](const fs::path& file, std::vector<u8>& buffer) {
        Init();
        Setup(file.string().c_str(), buffer.data(), static_cast<u32>(buffer.size()));
    };

    // Written whole, with nothing left beside it.
    start(a, game);
    FlushSecondaryBuffer();
    CHECK(!fs::exists(a)); // the game has written nothing
    RequestFlush();
    FlushSecondaryBuffer();
    CHECK(Text(a) == std::string(8192, '\1') && !WriteFailed && !NeedsFlush());
    CHECK(!fs::exists(a.string() + ".part"));

    // The folder cannot be reached: the save stays pending and is written by a later try.
    std::fill(game.begin(), game.end(), 2);
    fs::rename(root / "saves", root / "away");
    RequestFlush();
    FlushSecondaryBuffer();
    CHECK(WriteFailed && NeedsFlush());
    fs::rename(root / "away", root / "saves");
    CHECK(Text(a) == std::string(8192, '\1'));
    Flush(); // too soon after the failure
    CHECK(NeedsFlush());
    std::this_thread::sleep_for(std::chrono::milliseconds(3500));
    Flush();
    CHECK(!WriteFailed && !NeedsFlush() && Text(a) == std::string(8192, '\2'));

    // A full disk: /dev/full takes no byte. The save of before stays whole.
    std::error_code error;
    fs::create_symlink("/dev/full", a.string() + ".part", error);
    std::fill(game.begin(), game.end(), 3);
    RequestFlush();
    FlushSecondaryBuffer();
    CHECK(WriteFailed && NeedsFlush() && Text(a) == std::string(8192, '\2'));

    // The game ends with a save that could not be written: the next game's start leaves its file.
    DeInit();
    CHECK(!NeedsFlush() && !WriteFailed);
    start(b, next);
    CHECK(Text(a) == std::string(8192, '\2') && !fs::exists(b));
    RequestFlush();
    FlushSecondaryBuffer();
    CHECK(Text(b) == std::string(512, '\x09') && Text(a) == std::string(8192, '\2'));
    DeInit();
    FlushSecondaryBuffer(); // no game: nothing to write

    // A link to a save in another folder stays one.
    Put(root / "kept.sav", "old");
    fs::create_symlink(root / "kept.sav", root / "saves" / "link.sav");
    start(root / "saves" / "link.sav", next);
    RequestFlush();
    FlushSecondaryBuffer();
    CHECK(fs::is_symlink(root / "saves" / "link.sav") && Text(root / "kept.sav") == std::string(512, '\x09'));
    DeInit();

    // Reading: no file is no save; a shorter or longer file is read as far as it goes.
    std::vector<u8> into(8192, 0xFF);
    CHECK(ReadFile((root / "none.sav").string().c_str(), into.data(), 8192) && into[0] == 0xFF);
    CHECK(ReadFile(a.string().c_str(), into.data(), 8192) && into[0] == 2 && into[8191] == 2);
    CHECK(ReadFile(b.string().c_str(), into.data(), 8192) && into[0] == 9 && into[512] == 2);
    CHECK(ReadFile(a.string().c_str(), into.data(), 512) && into[511] == 2);
    Put(root / "empty.sav", "");
    CHECK(ReadFile((root / "empty.sav").string().c_str(), into.data(), 8192));
    // There, and cannot be read: refused, unless it can be within a second.
    fs::create_directories(root / "folder.sav");
    CHECK(!ReadFile((root / "folder.sav").string().c_str(), into.data(), 8192));
    fs::permissions(a, fs::perms::none);
    if (!std::ifstream(a)) { // root reads any file
        CHECK(!ReadFile(a.string().c_str(), into.data(), 8192));
        std::thread unlock([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(400));
            fs::permissions(a, fs::perms::owner_read | fs::perms::owner_write);
        });
        std::fill(into.begin(), into.end(), 0);
        CHECK(ReadFile(a.string().c_str(), into.data(), 8192) && into[0] == 2);
        unlock.join();
    }
    fs::permissions(a, fs::perms::owner_read | fs::perms::owner_write);
    fs::remove_all(root, error);
    std::printf(failures == 0 ? "DS save: all checks passed\n" : "DS save: %d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
