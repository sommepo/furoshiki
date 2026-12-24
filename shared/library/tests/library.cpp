// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include "library/console_rules.h"
#include "library/discs.h"
#include "library/scan_rules.h"
#include "testdata/test_data.h"
#include "text/unicode.h"

using Strings = std::vector<std::string>;

TEST_CASE("Discs: number, title and group key", "[library]") {
    const auto cases = SharedCases("discs");
    for (const auto& c : CasesOf(cases, "names")) {
        INFO(c.at("name"));
        REQUIRE(Library::DiscNumber(c.at("name").get<std::string>()) == c.at("number").get<int>());
        REQUIRE(Library::WithoutDisc(c.at("name").get<std::string>()) == c.at("without").get<std::string>());
    }
    for (const auto& c : CasesOf(cases, "keys")) {
        REQUIRE(Library::DiscGroupKey(c.at("path").get<std::string>()) == c.at("key").get<std::string>());
    }
}

TEST_CASE("Discs: files joined as games", "[library]") {
    for (const auto& c : CasesOf(SharedCases("discs"), "join")) {
        INFO(c.at("what"));
        std::vector<Library::FoundDisc> files;
        for (const auto& file : c.at("files")) {
            files.push_back({file.at("path"), file.at("record")});
        }
        REQUIRE(Library::JoinDiscs(files) == c.at("games").get<std::vector<std::vector<std::size_t>>>());
    }
}

TEST_CASE("Discs: the discs beside one, in order", "[library]") {
    const Strings folder{"/g/FF7 (Japan) (Disc 3).cue", "/g/FF7 (Japan) (Disc 1).cue", "/g/FF7 (Japan) (Disc 2).cue",
                         "/g/FF7 (Japan) (Disc 1).bin", "/g/Other (Japan) (Disc 1).cue"};
    REQUIRE(Library::DiscsBeside(folder[2], folder) == Strings{folder[1], folder[2], folder[0]});
    REQUIRE(Library::DiscsBeside("/x/One (Japan).iso", folder) == Strings{"/x/One (Japan).iso"});
    REQUIRE(Library::DiscsBeside("/x/Gone (Disc 2).iso", folder) == Strings{"/x/Gone (Disc 2).iso"});
}

TEST_CASE("Discs: the order a game starts with", "[library]") {
    for (const auto& c : CasesOf(SharedCases("discs"), "launch")) {
        INFO(c.at("what"));
        std::vector<Library::LaunchDisc> discs;
        for (const auto& disc : c.at("discs")) {
            discs.push_back({disc.at("path"), disc.at("id"), disc.at("record")});
        }
        REQUIRE(Library::DiscsForLaunch(discs, c.at("chosen"), c.at("remembered")) == c.at("order").get<Strings>());
    }
}

TEST_CASE("Scan rules: file types and cue sheets", "[library]") {
    const auto cases = SharedCases("scan_rules");
    for (const auto& c : CasesOf(cases, "types")) {
        INFO(c);
        const Strings& types = Library::GameTypes(c.at(0).get<std::string>());
        REQUIRE((std::find(types.begin(), types.end(), c.at(1).get<std::string>()) != types.end()) == c.at(2).get<bool>());
    }
    for (const auto& c : CasesOf(cases, "sheets")) {
        INFO(c);
        REQUIRE(Library::SheetsFor(c.at(0).get<std::string>(), c.at(1).get<Strings>()) == c.at(2).get<Strings>());
    }
}

TEST_CASE("Scan rules: a game on a drive that is not connected", "[library]") {
    const auto away = [](const std::string& path, const Strings& folders, const Strings& there) {
        return Library::OnMissingDrive(path, folders, [&](const std::string& folder) {
            return std::find(there.begin(), there.end(), folder) != there.end();
        });
    };
    REQUIRE(away("E:/Games/PSP/a.iso", {"D:/Games", "E:/Games"}, {"D:/", "D:/Games"}));
    REQUIRE(away("E:/a.iso", {"E:/"}, {"C:/"}));
    REQUIRE(away("//nas/games/a.iso", {"//nas/games"}, {}));
    REQUIRE(away("/run/media/me/USB/Games/a.iso", {"/run/media/me/USB/Games/"}, {"/run/media/me"}));
    // The folder was deleted, is there, or is none of the library's.
    REQUIRE_FALSE(away("E:/Games/a.iso", {"E:/Games"}, {"E:/"}));
    REQUIRE_FALSE(away("E:/Games/a.iso", {"E:/Games"}, {"E:/", "E:/Games"}));
    REQUIRE_FALSE(away("E:/Games/a.iso", {}, {}));
    REQUIRE_FALSE(away("E:/Games 2/a.iso", {"E:/Games"}, {}));
    REQUIRE_FALSE(away("/home/me/Games/a.iso", {"/home/me/Games"}, {"/home/me"}));
}

TEST_CASE("Text: UTF-8, UTF-16 and lower case", "[text]") {
    REQUIRE(Text::ToUtf8(Text::ToUtf16("a𠮟é日")) == "a𠮟é日");
    REQUIRE(Text::ToUtf16("𠮟").size() == 2);
    REQUIRE(Text::ToUtf8(std::u16string(1, u'\xD842')) == "\uFFFD");
    REQUIRE(Text::ToUtf16("\xE6\x97") == u"\uFFFD\uFFFD");
    REQUIRE(Text::Lower("ABC ÉЖΩ ＦＦⅦ ß ひ") == "abc éжω ｆｆⅶ ß ひ");
    REQUIRE(Text::Trimmed("　 a b\t　") == "a b");
    REQUIRE(Text::Trimmed(" 　") == "");
}

TEST_CASE("Consoles: the console a game's ID is of", "[library]") {
    for (const auto& c : CasesOf(SharedCases("console_ids"), "ids")) {
        INFO(c.at(0));
        REQUIRE(Library::ConsoleOfId(c.at(0).get<std::string>()) == c.at(1).get<std::string>());
    }
}

TEST_CASE("Consoles: a game known by its ID alone", "[library]") {
    for (const auto& c : CasesOf(SharedCases("console_ids"), "places")) {
        INFO(c);
        std::vector<Library::ListedGame> listed;
        for (const auto& game : c.at(1)) {
            listed.push_back({game.at(0), game.at(1)});
        }
        const Library::ListedGame found = Library::PlaceOfGame(c.at(0).get<std::string>(), listed);
        REQUIRE(found.console == c.at(2).get<std::string>());
        REQUIRE(found.id == c.at(3).get<std::string>());
    }
    for (const auto& c : CasesOf(SharedCases("console_ids"), "names")) {
        INFO(c);
        REQUIRE(Library::ConsoleName(c.at(0).get<std::string>()) == c.at(1).get<std::string>());
    }
}
