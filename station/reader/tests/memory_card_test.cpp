// SPDX-FileCopyrightText: Station Reader fork contributors
// SPDX-License-Identifier: GPL-3.0-or-later

// A PlayStation memory card's file (src/core/memory_card.cpp): when one is made, read, refused
// and written again. Built by tools/reader/build-core.sh station-card-test, with DuckStation's
// core and this file's hooks in place of the program's.

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "common/audio_stream.h"
#include "common/byte_stream.h"
#include "core/cpu_core.h"
#include "core/host_interface.h"
#include "core/memory_card.h"
#include "core/system.h"
#include "core/timing_event.h"
#include "reader/core/emulator.h"

namespace fs = std::filesystem;

namespace {
int failures = 0;
int written = 0, failed = 0;

#define CHECK(condition)                                                                 \
    do {                                                                                 \
        if (!(condition)) {                                                              \
            std::printf("FAILED: %s (line %d)\n", #condition, __LINE__);                 \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

class TestHost final : public HostInterface {
public:
    TestHost() { g_host_interface = this; }
    std::string GetStringSettingValue(const char*, const char*, const char* value) override { return value; }
    std::vector<std::string> GetSettingStringList(const char*, const char*) override { return {}; }
    std::unique_ptr<ByteStream> OpenPackageFile(const char*, u32) override { return {}; }
    bool AcquireHostDisplay() override { return false; }
    void ReleaseHostDisplay() override {}
    std::unique_ptr<AudioStream> CreateAudioStream(AudioBackend) override { return {}; }
};

void Put(const fs::path& path, const std::string& bytes) {
    std::ofstream(path, std::ios::binary | std::ios::trunc) << bytes;
}

std::string Text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::string Bytes(const MemoryCard& card) {
    return {reinterpret_cast<const char*>(card.GetData().data()), card.GetData().size()};
}

/// The console's time goes on by `seconds`: the cards' save events run.
void Pass(int seconds) {
    for (int i = 0; i < seconds; ++i) {
        CPU::g_state.pending_ticks = System::MASTER_CLOCK;
        TimingEvents::RunEvents();
    }
}

/// Writes a frame of `byte` to block 1 as a game does, so that the card is changed.
void Write(MemoryCard& card, u8 byte) {
    const u16 frame = 64;
    u8 out = 0;
    u8 sum = static_cast<u8>(frame >> 8) ^ static_cast<u8>(frame & 0xFF);
    card.ResetTransferState();
    for (const u8 in : {u8{0x81}, u8{0x57}, u8{0}, u8{0}, static_cast<u8>(frame >> 8), static_cast<u8>(frame & 0xFF)}) {
        card.Transfer(in, &out);
    }
    for (int i = 0; i < 128; ++i) {
        card.Transfer(byte, &out);
        sum ^= byte;
    }
    for (const u8 in : {sum, u8{0}, u8{0}, u8{0}}) {
        card.Transfer(in, &out);
    }
}
} // namespace

// The program's side of the core, as far as DuckStation's core asks for it.
namespace Reader::Emu {
void OnRunningGameChanged(const std::string&, const std::string&, void*) {}
void OnShutdown() {}
void OnFrame() {}
void OnStateLoaded() {}
bool AnyHooks() { return false; }
void HookAt(uint32_t) {}
void BeforeMemoryCard(int, const std::string&) {}
void OnMemoryCardWritten(const std::string&) { ++written; }
void OnMemoryCardWriteFailed(const std::string&) { ++failed; }
void OnMemoryCardUnreadable(const std::string&) {}
std::string MemoryCardPathOf(const std::string&) { return {}; }
void OnAudio(const int16_t*, std::size_t) {}
} // namespace Reader::Emu

int main() {
    const fs::path root = fs::temp_directory_path() /
                          ("station-card-test-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    TestHost host;
    TimingEvents::Initialize();
    const auto clock = TimingEvents::CreateTimingEvent("Clock", 1 << 30, 1 << 30, [](void*, TickCount, TickCount) {}, nullptr, true);

    const fs::path file = root / "SLPS-00001_1.mcd";
    const std::string path = file.string();
    std::string saved;
    {
        // No file: a formatted card, written when it is first put in.
        const auto card = MemoryCard::Open(path);
        CHECK(card != nullptr);
        if (card == nullptr) {
            return 1;
        }
        CHECK(Bytes(*card).substr(0, 2) == "MC" && !fs::exists(file));
        card->Reset();
        CHECK(fs::file_size(file) == 128 * 1024 && written == 1);
        Write(*card, 0x5A);
        CHECK(card->HasUnsavedChanges());
        Pass(7);
        CHECK(!card->HasUnsavedChanges() && written == 2);
        saved = Text(file);
        CHECK(saved == Bytes(*card) && saved.find(std::string(128, '\x5A')) != std::string::npos);
    }
    {
        // A card that is there is read, and not written again.
        const auto card = MemoryCard::Open(path);
        CHECK(card != nullptr && Bytes(*card) == saved && !card->HasUnsavedChanges());
    }
    CHECK(Text(file) == saved && written == 2);

    // Of another size, or empty: refused, and left as it is.
    for (const std::string& other : {std::string(saved.substr(0, 100 * 1024)), saved + "more", std::string{}}) {
        const fs::path wrong = root / "wrong.mcd";
        Put(wrong, other);
        const fs::file_time_type time = fs::last_write_time(wrong);
        CHECK(MemoryCard::Open(wrong.string()) == nullptr);
        CHECK(Text(wrong) == other && fs::last_write_time(wrong) == time);
    }
    // There and cannot be read as a file.
    fs::create_directories(root / "folder.mcd");
    CHECK(MemoryCard::Open((root / "folder.mcd").string()) == nullptr);
#ifndef _WIN32
    // Locked at first, free half a second later: read. (Root reads any file.)
    fs::permissions(file, fs::perms::none);
    if (!std::ifstream(file)) {
        CHECK(MemoryCard::Open(path) == nullptr);
        std::thread unlock([&] {
            std::this_thread::sleep_for(std::chrono::milliseconds(500));
            fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
        });
        const auto card = MemoryCard::Open(path);
        CHECK(card != nullptr && Bytes(*card) == saved);
        unlock.join();
    }
    fs::permissions(file, fs::perms::owner_read | fs::perms::owner_write);
#endif
    CHECK(Text(file) == saved);

    {
        // A write that fails: the file of before stays, and the changes are written again later.
        written = failed = 0;
        auto card = MemoryCard::Open(path);
        const fs::path away = root / "away", folder = root / "game";
        fs::create_directories(folder);
        card->SetFilename((folder / "card.mcd").string());
        Write(*card, 0x33);
        Pass(6);
        CHECK(written == 1 && failed == 0);
        const std::string before = Text(folder / "card.mcd");
        fs::rename(folder, away); // the folder is gone: nothing can be written
        Write(*card, 0x44);
        Pass(6);
        CHECK(failed == 1 && card->HasUnsavedChanges());
        Pass(5);
        CHECK(failed == 2 && card->HasUnsavedChanges());
        fs::rename(away, folder);
        CHECK(Text(folder / "card.mcd") == before);
        Pass(5);
        CHECK(written == 2 && !card->HasUnsavedChanges() && Text(folder / "card.mcd") == Bytes(*card));
        Pass(20);
        CHECK(written == 2 && failed == 2);

        // A card taken from a savestate in its place takes the unwritten changes over.
        fs::rename(folder, away);
        Write(*card, 0x55);
        CHECK(!card->SaveNowIfChanged() && card->HasUnsavedChanges());
        auto other = std::make_unique<MemoryCard>();
        other->GetData() = card->GetData();
        other->SetFilename(card->GetFilename());
        other->TakeUnsavedChanges(*card);
        card = std::move(other);
        fs::rename(away, folder);
        Pass(6);
        CHECK(!card->HasUnsavedChanges() && Text(folder / "card.mcd") == Bytes(*card));
    }
#ifdef __linux__
    // A disk that fills as the last bytes are written: said, and no part of a card is put in
    // the file's place.
    {
        const fs::path small = root / "small";
        Put(small, "before");
        auto stream = ByteStream_OpenFileStream(small.string().c_str(), BYTESTREAM_OPEN_CREATE | BYTESTREAM_OPEN_TRUNCATE |
                                                                            BYTESTREAM_OPEN_WRITE | BYTESTREAM_OPEN_ATOMIC_UPDATE |
                                                                            BYTESTREAM_OPEN_STREAMED);
        CHECK(stream != nullptr);
        CHECK(stream->Write2("abc", 3)); // held by the stream until it is flushed
        int found = 0;
        for (const auto& entry : fs::directory_iterator("/proc/self/fd")) {
            std::error_code error;
            const fs::path target = fs::read_symlink(entry.path(), error);
            if (!error && target.string().rfind(small.string() + ".", 0) == 0) {
                // The stream's file becomes /dev/full, which takes no byte.
                const int fd = std::stoi(entry.path().filename().string());
                std::FILE* full = std::fopen("/dev/full", "wb");
                CHECK(dup2(fileno(full), fd) == fd);
                std::fclose(full);
                ++found;
            }
        }
        CHECK(found == 1); // and no second descriptor of it is left open
        CHECK(!stream->Commit());
        stream.reset();
        CHECK(Text(small) == "before");
    }
#endif
    std::error_code error;
    fs::remove_all(root, error);
    std::printf(failures == 0 ? "memory card: all checks passed\n" : "memory card: %d checks failed\n", failures);
    return failures == 0 ? 0 : 1;
}
