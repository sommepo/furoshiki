// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests of what the Saves page reads from a console's folders (saves_index.h), of the rule for
// going on from a resume state, and of the state files the cores made from a libretro build
// write (cores/libretro/state_file.h), with made-up files in a folder of their own.
//   reader-saves-tests

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
#include "saves_index.h"
#include "state_file.h"

namespace fs = std::filesystem;

namespace {

int failures = 0;

#define CHECK(condition)                                                                    \
    do {                                                                                    \
        if (!(condition)) {                                                                 \
            std::fprintf(stderr, "%s:%d: CHECK(%s) failed\n", __FILE__, __LINE__, #condition); \
            ++failures;                                                                     \
        }                                                                                   \
    } while (false)

void Put(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

std::string Text(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

void SetTime(const fs::path& path, int seconds_ago) {
    fs::last_write_time(path, fs::file_time_type::clock::now() - std::chrono::seconds(seconds_ago));
}

const Saves::State* Find(const std::vector<Saves::State>& states, const std::string& file_name) {
    for (const Saves::State& state : states) {
        if (state.file.filename() == file_name) {
            return &state;
        }
    }
    return nullptr;
}

void TestStateNames() {
    Saves::State state;
    // A core made from a libretro build, before and since the game's ID is in the name.
    CHECK(Saves::ReadStateName("game.iso.1.state", state) && state.game == "game.iso" && state.id.empty() && state.slot == 1);
    CHECK(Saves::ReadStateName("game.iso.id-ULJM05887.99.state", state) && state.game == "game.iso" &&
          state.id == "ULJM05887" && state.slot == 99);
    CHECK(Saves::ReadStateName("My.Game v1.2.cso.id-NPJH-50001.3.state", state) && state.game == "My.Game v1.2.cso" &&
          state.id == "NPJH-50001" && state.slot == 3);
    // A file name that only looks like it has an ID keeps its name whole.
    CHECK(Saves::ReadStateName("odd.id-x.iso.2.state", state) && state.game == "odd.id-x.iso" && state.id.empty());
    CHECK(!Saves::ReadStateName("game.iso.state", state) && !Saves::ReadStateName("game.iso.1.state.part", state));
    // The PS2: the serial, and the disc's checksum kept (two revisions share a serial).
    CHECK(Saves::ReadStateName("SLPM-66302 (7800DC84).01.p2s", state) && state.game == "SLPM-66302" &&
          state.edition == "7800DC84" && state.slot == 1);
    CHECK(Saves::ReadStateName("SLPM-66302 (2222abcd).99.p2s", state) && state.edition == "2222ABCD" && state.slot == 99);
    CHECK(!Saves::ReadStateName("SLPM-66302 (7800DC84).resume.p2s", state));
    // The PlayStation.
    CHECK(Saves::ReadStateName("SLPS-01234_2.sav", state) && state.game == "SLPS-01234" && state.slot == 2 &&
          state.id.empty() && state.edition.empty());
    // The older form of the call.
    std::string game;
    int slot = 0;
    CHECK(Saves::ReadStateName("game.iso.id-ULJM05887.4.state", game, slot) && game == "game.iso" && slot == 4);

    // The name the page expects is the name the cores write.
    for (const char* id : {"", "ULJM05887", "T-8102N", "HDR 0072/b", "0004000000123400", "日本"}) {
        CHECK(Saves::StateName("game.iso", id, 7) == ReaderCore::StateFile::Name("game.iso", id, 7));
    }
    CHECK(Saves::StateName("game.iso", "ULJM05887", 99) == "game.iso.id-ULJM05887.99.state");
    CHECK(Saves::StateName("game.iso", "", 99) == "game.iso.99.state");
    CHECK(Saves::StateName("game.iso", "HDR 0072/b", 1) == "game.iso.id-HDR_0072_b.1.state");
    // And is read back as written.
    CHECK(Saves::ReadStateName(Saves::StateName("a b.cso", "NPJH-50001", 10), state) && state.game == "a b.cso" &&
          state.id == "NPJH-50001" && state.slot == 10);
}

void TestListAndAdopt(const fs::path& root) {
    const fs::path states = root / "states";
    Put(states / "game.iso.1.state", "old one");
    Put(states / "game.iso.99.state", "old resume");
    Put(states / "game.iso.id-AAAA00001.1.state", "A's one");
    Put(states / "other.iso.2.state", "other");
    Put(states / "SLPM-66302 (11111111).01.p2s", "first revision");
    Put(states / "SLPM-66302 (22222222).01.p2s", "second revision");
    Put(states / "game.iso.3.state.part", "half a state");
    Put(states / "pictures" / "AAAA00001" / "1.png", "picture");
    auto listed = Saves::ListStates(states);
    CHECK(listed.size() == 6);
    const Saves::State* first = Find(listed, "SLPM-66302 (11111111).01.p2s");
    const Saves::State* second = Find(listed, "SLPM-66302 (22222222).01.p2s");
    CHECK(first != nullptr && second != nullptr && first->game == second->game && first->edition == "11111111" &&
          second->edition == "22222222");
    const std::string json = Saves::StatesJson(listed);
    CHECK(json.find("\"id\":\"AAAA00001\"") != std::string::npos && json.find("\"edition\":\"22222222\"") != std::string::npos);

    // The older files become the one game's: slot 1 has a state with the ID already, which is
    // kept, and the older file stays beside it; the resume state is renamed.
    CHECK(Saves::AdoptOldStates(states, "game.iso", "AAAA00001") == 1);
    CHECK(Text(states / "game.iso.id-AAAA00001.1.state") == "A's one");
    CHECK(Text(states / "game.iso.1.state") == "old one");
    CHECK(Text(states / "game.iso.id-AAAA00001.99.state") == "old resume");
    CHECK(!fs::exists(states / "game.iso.99.state"));
    CHECK(Text(states / "other.iso.2.state") == "other");
    // Nothing without an ID or a name, and nothing the second time.
    CHECK(Saves::AdoptOldStates(states, "other.iso", "") == 0);
    CHECK(Saves::AdoptOldStates(states, "", "AAAA00001") == 0);
    CHECK(Saves::AdoptOldStates(states, "game.iso", "AAAA00001") == 0);
    CHECK(Saves::AdoptOldStates(root / "no such folder", "game.iso", "AAAA00001") == 0);
}

void TestNewestSave(const fs::path& root) {
    // A PSP's SAVEDATA: game A's two folders and game B's one. B saved last.
    const fs::path savedata = root / "PSP" / "SAVEDATA";
    Put(savedata / "ULJM05887DATA00" / "DATA.BIN", "a");
    Put(savedata / "ULJM05887SYSTEM" / "SYS.BIN", "a");
    Put(savedata / "ULJS00219DATA00" / "DATA.BIN", "b");
    SetTime(savedata / "ULJM05887DATA00" / "DATA.BIN", 500);
    SetTime(savedata / "ULJM05887SYSTEM" / "SYS.BIN", 300);
    SetTime(savedata / "ULJS00219DATA00" / "DATA.BIN", 10);
    const std::vector<Saves::SaveSpot> a{{Saves::SaveSpot::Prefix, "ULJM05887", savedata}};
    const std::vector<Saves::SaveSpot> b{{Saves::SaveSpot::Prefix, "ULJS00219", savedata}};
    const std::vector<Saves::SaveSpot> all{{Saves::SaveSpot::Folder, "", savedata}};
    const int64_t newest_a = Saves::NewestSave(a), newest_b = Saves::NewestSave(b);
    CHECK(newest_a > 0 && newest_b > newest_a);
    CHECK(Saves::NewestSave(all) == newest_b);
    // B saving again changes nothing for A.
    SetTime(savedata / "ULJS00219DATA00" / "DATA.BIN", 1);
    CHECK(Saves::NewestSave(a) == newest_a && Saves::NewestSave(b) > newest_b);
    // A file, a folder that is not there, and none at all.
    const std::vector<Saves::SaveSpot> file{{Saves::SaveSpot::File, "", savedata / "ULJM05887SYSTEM" / "SYS.BIN"}};
    CHECK(Saves::NewestSave(file) > 0 && Saves::NewestSave(file) <= newest_a);
    CHECK(Saves::NewestSave({{Saves::SaveSpot::Folder, "", root / "nothing here"}}) == 0);
    CHECK(Saves::NewestSave({{Saves::SaveSpot::Prefix, "NONE00000", savedata}}) == 0);
    CHECK(Saves::NewestSave({}) == 0);
}

void TestDecideResume() {
    Saves::ResumeFacts facts;
    facts.note = true;
    facts.note_path = "/games/a.iso";
    facts.game_path = "/games/a.iso";
    facts.note_saves_ms = 1000;
    facts.saves_ms = 1000;
    facts.state = true;
    CHECK(Saves::DecideResume(facts) == Saves::Resume::Offer);
    // No state: nothing, whatever the note says.
    Saves::ResumeFacts none = facts;
    none.state = false;
    CHECK(Saves::DecideResume(none) == Saves::Resume::None);
    // The game saved since (or save sync brought a save): not offered by itself, still there.
    Saves::ResumeFacts saved = facts;
    saved.saves_ms = 2000;
    CHECK(Saves::DecideResume(saved) == Saves::Resume::Manual);
    // Another disc's note, and no note (quit without saving since).
    Saves::ResumeFacts other = facts;
    other.note_path = "/games/b.iso";
    CHECK(Saves::DecideResume(other) == Saves::Resume::Manual);
    Saves::ResumeFacts no_note = facts;
    no_note.note = false;
    CHECK(Saves::DecideResume(no_note) == Saves::Resume::Manual);
}

void TestStateFiles(const fs::path& root) {
    using namespace ReaderCore::StateFile;
    const fs::path file = root / "slots" / "game.iso.id-AAAA00001.1.state";
    fs::create_directories(file.parent_path());
    std::string why;
    const std::string first(4096, 'a'), second(8192, 'b');
    CHECK(Write(file, first.data(), first.size(), why) && Text(file) == first);
    CHECK(!fs::exists(file.string() + ".part"));
    CHECK(Write(file, second.data(), second.size(), why) && Text(file) == second);

    // What a save cut off before left beside the slot is written over, and the slot stays whole.
    Put(file.string() + ".part", "half");
    CHECK(Text(file) == second);
    CHECK(Write(file, first.data(), first.size(), why) && Text(file) == first && !fs::exists(file.string() + ".part"));

#ifndef _WIN32
    // A full disk: the new state's file is /dev/full, which takes no byte. The slot keeps the
    // state of before and the failure is said.
    if (fs::exists("/dev/full")) {
        std::error_code error;
        fs::create_symlink("/dev/full", file.string() + ".part", error);
        if (!error) {
            const std::string third(1 << 20, 'c');
            why.clear();
            CHECK(!Write(file, third.data(), third.size(), why));
            CHECK(!why.empty());
            CHECK(Text(file) == first);
            CHECK(!fs::is_symlink(file.string() + ".part"));
        }
    }
#endif
    // A folder that is not there: refused, nothing made.
    CHECK(!Write(root / "no such folder" / "x.1.state", first.data(), first.size(), why));

    // Reading: whole, refused when larger than a state can be, and nothing for an empty slot.
    std::vector<std::uint8_t> bytes;
    CHECK(Read(file, 1 << 20, bytes, why) && bytes.size() == first.size() && bytes[0] == 'a');
    CHECK(!Read(file, 1000, bytes, why) && bytes.empty() && why.find("too large") != std::string::npos);
    CHECK(!Read(root / "slots" / "none.1.state", 1 << 20, bytes, why) && why == "nothing in that slot");
    Put(root / "slots" / "empty.1.state", "");
    CHECK(!Read(root / "slots" / "empty.1.state", 1 << 20, bytes, why) && why == "nothing in that slot");
}

}  // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("reader-saves-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(root);
    TestStateNames();
    TestListAndAdopt(root / "list");
    TestNewestSave(root / "newest");
    TestDecideResume();
    TestStateFiles(root / "files");
    std::error_code error;
    fs::remove_all(root, error);
    if (failures != 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::printf("reader-saves-tests: all passed\n");
    return 0;
}
