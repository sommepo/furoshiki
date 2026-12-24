// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <chrono>
#include <fstream>
#include <sstream>
#include <catch2/catch_test_macros.hpp>
#include "saves/psp_stick.h"

namespace fs = std::filesystem;
using namespace std::chrono_literals;

namespace {

struct Folder {
    fs::path root = fs::temp_directory_path() / ("psp-stick-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Folder() {
        std::error_code error;
        fs::remove_all(root, error);
    }
    void Write(const std::string& file, const std::string& text, std::chrono::seconds ago) const {
        fs::create_directories((root / file).parent_path());
        std::ofstream(root / file) << text;
        fs::last_write_time(root / file, fs::file_time_type::clock::now() - ago);
    }
    [[nodiscard]] std::string Read(const fs::path& file) const {
        std::ifstream in(root / file);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }
};

} // namespace

TEST_CASE("PSP stick: a folder named PSP is the PSP folder itself", "[saves]") {
    REQUIRE(Saves::PspFolder("/a/saves") == fs::path("/a/saves/PSP"));
    REQUIRE(Saves::PspFolder("/a/PSP") == fs::path("/a/PSP"));
    REQUIRE(Saves::PspFolder("/a/psp/") == fs::path("/a/psp"));
    REQUIRE(Saves::PspFolder("/a/PSP saves") == fs::path("/a/PSP saves/PSP"));
}

TEST_CASE("PSP stick: where a copied file goes", "[saves]") {
    REQUIRE(Saves::PspCopyPath("/a/saves", "/b/PSP", "PSP/SAVEDATA/X/D.BIN") == "SAVEDATA/X/D.BIN");
    REQUIRE(Saves::PspCopyPath("/a/saves", "/b/PSP", "PAUTH/x") == "PAUTH/x");
    REQUIRE(Saves::PspCopyPath("/b/PSP", "/a/saves", "SAVEDATA/X/D.BIN") == "PSP/SAVEDATA/X/D.BIN");
    REQUIRE(Saves::PspCopyPath("/b/PSP", "/a/saves", "EXDATA/x") == "EXDATA/x");
    REQUIRE(Saves::PspCopyPath("/a/saves", "/b/other", "PSP/SAVEDATA/X/D.BIN") == "PSP/SAVEDATA/X/D.BIN");
    REQUIRE(Saves::PspCopyPath("/a/PSP", "/b/psp", "SAVEDATA/X/D.BIN") == "SAVEDATA/X/D.BIN");
    REQUIRE_FALSE(Saves::PspCopyPath("/a/PSP", "/b/saves", "PSP/SAVEDATA/X/D.BIN"));
    REQUIRE_FALSE(Saves::PspCopyPath("/a/PSP", "/b/saves", "Replaced saves/1/X/D.BIN"));
}

TEST_CASE("PSP stick: saves copied one folder too deep are found again", "[saves]") {
    const Folder at;
    at.Write("PSP/PSP/SAVEDATA/ONLY/DATA.BIN", "copied", 1000s);
    at.Write("PSP/PSP/SAVEDATA/NEWER/DATA.BIN", "copied newer", 100s);
    at.Write("PSP/PSP/SAVEDATA/NEWER/PARAM.SFO", "sfo", 5000s);
    at.Write("PSP/SAVEDATA/NEWER/DATA.BIN", "first", 1000s);
    at.Write("PSP/PSP/SAVEDATA/OLDER/DATA.BIN", "copied older", 1000s);
    at.Write("PSP/SAVEDATA/OLDER/DATA.BIN", "played since", 100s);
    at.Write("PSP/PSP/GAME/G/EBOOT.PBP", "installed", 1000s);
    const auto when = fs::last_write_time(at.root / "PSP/PSP/SAVEDATA/ONLY/DATA.BIN");

    const Saves::PspRepair done = Saves::RepairPspStick(at.root / "PSP");
    REQUIRE(done.added == 1);
    REQUIRE(done.replaced == 1);
    REQUIRE(done.older == 1);
    REQUIRE(done.failed == 0);
    REQUIRE(at.Read("PSP/SAVEDATA/ONLY/DATA.BIN") == "copied");
    REQUIRE(fs::last_write_time(at.root / "PSP/SAVEDATA/ONLY/DATA.BIN") == when);
    REQUIRE(at.Read("PSP/SAVEDATA/NEWER/DATA.BIN") == "copied newer");
    REQUIRE(at.Read("PSP/SAVEDATA/NEWER/PARAM.SFO") == "sfo");
    REQUIRE(at.Read("PSP/SAVEDATA/OLDER/DATA.BIN") == "played since");
    REQUIRE(at.Read("PSP/GAME/G/EBOOT.PBP") == "installed");
    // Nothing is lost: the replaced save, and the copies where they were.
    REQUIRE(at.Read(done.kept / "NEWER/DATA.BIN") == "first");
    REQUIRE(at.Read("PSP/PSP/SAVEDATA/OLDER/DATA.BIN") == "copied older");
    REQUIRE(at.Read("PSP/PSP/SAVEDATA/ONLY/DATA.BIN") == "copied");

    // Once: a save deleted in the game stays deleted.
    fs::remove_all(at.root / "PSP/SAVEDATA/ONLY");
    const Saves::PspRepair again = Saves::RepairPspStick(at.root / "PSP");
    REQUIRE(again.added + again.replaced + again.older + again.failed == 0);
    REQUIRE_FALSE(fs::exists(at.root / "PSP/SAVEDATA/ONLY"));
}

TEST_CASE("PSP stick: a folder of another name is left as it is", "[saves]") {
    const Folder at;
    at.Write("saves/PSP/SAVEDATA/A/DATA.BIN", "a", 10s);
    const Saves::PspRepair done = Saves::RepairPspStick(at.root / "saves");
    REQUIRE(done.added + done.replaced + done.failed == 0);
    REQUIRE_FALSE(fs::exists(at.root / "saves/SAVEDATA"));
    REQUIRE_FALSE(fs::exists(at.root / "saves/PSP/.furoshiki-moved"));
}

TEST_CASE("PSP stick: a save that cannot be put in place leaves the one there and is tried again", "[saves]") {
    const Folder at;
    at.Write("PSP/PSP/SAVEDATA/A/DATA.BIN", "newer", 10s);
    at.Write("PSP/SAVEDATA/A/DATA.BIN", "older", 1000s);
    // A file where the folder of replaced saves would be made: the old save cannot be set aside.
    at.Write("PSP/Replaced saves", "", 10s);
    REQUIRE(Saves::RepairPspStick(at.root / "PSP").failed == 1);
    REQUIRE(at.Read("PSP/SAVEDATA/A/DATA.BIN") == "older");
    fs::remove(at.root / "PSP/Replaced saves");
    REQUIRE(Saves::RepairPspStick(at.root / "PSP").replaced == 1);
    REQUIRE(at.Read("PSP/SAVEDATA/A/DATA.BIN") == "newer");
}
