// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Tests of the core manager (core_manager.h), with made-up cores and games in a folder of
// their own: no core is loaded.
//   reader-cores-tests

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>
#include "core_manager.h"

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

void Write(const fs::path& path, const std::string& text) {
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << text;
}

#ifdef _WIN32
const std::string Suffix = ".dll";
#else
const std::string Suffix = ".so";
#endif

std::string Manifest(const std::string& id, const std::string& extra = {}) {
    return R"({"format":1,"id":")" + id + R"(","key":"system4","name":")" + id +
           R"(","system":"AliceSoft System 4","short":"System 4","app":"xsystem4","api_version":1,)"
           R"("identifies":true,"types":["AIN"],"settings":[{"key":"picture.scale","label":"Scale","kind":2,)"
           R"("default":"2","choices":["1","2"],"choice_labels":["Small"]}])" +
           extra + "}";
}

void TestFileNames() {
    CHECK(Cores::CoreIdOfFile("reader_core_pcsx2.dll") == "pcsx2");
    CHECK(Cores::CoreIdOfFile("libreader_core_armsx2.so") == "armsx2");
    CHECK(Cores::CoreIdOfFile("reader_core_xsystem4_rancex.so") == "xsystem4_rancex");
    CHECK(Cores::CoreIdOfFile("reader-home").empty());
    CHECK(Cores::CoreIdOfFile("reader_core_.so").empty());
    const auto folders = Cores::CoreFolders("", "/p", "/app");
    CHECK((folders == std::vector<std::string>{"/p/cores", "/app/cores", "/app"}));
    CHECK(Cores::CoreFolders("/t", "/p", "/app").front() == "/t");
}

void TestFinding(const fs::path& root) {
    const fs::path user = root / "program/cores";
    const fs::path app = root / "app";
    Write(user / "xsystem4" / ("reader_core_xsystem4" + Suffix), "");
    Write(user / ".xsystem4_rancex.download" / ("reader_core_xsystem4_rancex" + Suffix), "");
    Write(app / "cores" / "xsystem4" / ("reader_core_xsystem4" + Suffix), ""); // the user's copy wins
    Write(app / "cores" / "xsystem4_rancex" / ("reader_core_xsystem4_rancex" + Suffix), "");
    Write(app / "cores" / "armsx2" / ("libreader_core_armsx2" + Suffix), ""); // Android's file name
    Write(app / "cores" / ("reader_core_ppsspp" + Suffix), "");
    Write(app / "cores" / ("reader_core_ppsspp.stripped" + Suffix), "");
    const auto cores = Cores::FindInstalledCores(
        Cores::CoreFolders("", (root / "program").string(), app.string()), user.string());
    std::vector<std::string> ids;
    for (const auto& core : cores) {
        ids.push_back(core.id);
    }
    CHECK((ids == std::vector<std::string>{"xsystem4", "armsx2", "xsystem4_rancex", "ppsspp"}));
    CHECK(cores.size() == 4 && cores[0].user_data && !cores[1].user_data);
    CHECK(cores.size() == 4 && cores[0].binary.find("program/cores") != std::string::npos);
}

void TestManifest() {
    Cores::CoreManifest manifest;
    std::string error;
    CHECK(Cores::ParseCoreJson(Manifest("xsystem4"), manifest, error));
    CHECK(manifest.key == "system4" && manifest.app == "xsystem4" && manifest.identifies);
    CHECK(manifest.script_api == Cores::DefaultScriptApi);
    CHECK((manifest.types == std::vector<std::string>{"ain"}));
    CHECK(manifest.settings.size() == 1 && manifest.settings[0].choice_labels.size() == 2 &&
          manifest.settings[0].choice_labels[0] == "Small" && manifest.settings[0].choice_labels[1].empty());
    CHECK(manifest.Plays("xsystem4") && manifest.Plays("reader-home-system4") && !manifest.Plays("ppsspp"));
    CHECK(Cores::ParseCoreJson(Manifest("x", R"(,"script_api":2)"), manifest, error) && manifest.script_api == 2);
    CHECK(!Cores::ParseCoreJson(R"({"format":9,"key":"a","app":"b"})", manifest, error) && !error.empty());
    CHECK(!Cores::ParseCoreJson(R"({"format":1,"key":"a"})", manifest, error));
    CHECK(!Cores::ParseCoreJson("not json", manifest, error));
}

void TestScriptApi() {
    CHECK(Cores::ScriptApiOf("-- reader: title Rance 01\nreader.on_frame = nil\n") == 1);
    CHECK(Cores::ScriptApiOf("\xEF\xBB\xBF-- reader: title X\n-- reader: script_api 2\nlocal a = 1\n") == 2);
    CHECK(Cores::ScriptApiOf("\n  -- reader: script_api  3  \r\n") == 3);
    // Only the header at the top counts.
    CHECK(Cores::ScriptApiOf("local a = 1\n-- reader: script_api 2\n") == 1);
    CHECK(Cores::ScriptApiOf("-- reader: script_api two\n") == 1);
    Cores::CoreManifest core;
    core.system = "AliceSoft System 4";
    core.script_api = 1;
    CHECK(Cores::CheckScript("-- reader: title X\n", core).empty());
    const std::string newer = Cores::CheckScript("-- reader: script_api 2\n", core);
    CHECK(newer.find("newer AliceSoft System 4 core") != std::string::npos);
    core.script_api = 2;
    CHECK(Cores::CheckScript("-- reader: title X\n", core).find("older") != std::string::npos);
}

void TestCache(const fs::path& root) {
    // The text the program wrote before the core manager (Qt's compact JSON) is read as it is.
    Cores::IdentifiedCache cache;
    CHECK(cache.LoadText(R"({"xsystem4_rancex":{"core":"10:20","files":{"/g/RanceX/Rance10.ain":)"
                         R"({"id":"RANCE10","stamp":"5:6","title":"ランス10"},"/g/Rance01/Rance01.ain":{"id":"","stamp":"7:8","title":""}}}})"));
    CHECK(cache.Find("xsystem4_rancex", "/g/RanceX/Rance10.ain").value_or(Cores::Identified{}).title == "ランス10");
    CHECK(cache.Find("xsystem4_rancex", "/g/RanceX/Rance10.ain", "5:6").has_value());
    CHECK(!cache.Find("xsystem4_rancex", "/g/RanceX/Rance10.ain", "5:7").has_value());
    CHECK(cache.FilesOf("xsystem4_rancex", "10:20").size() == 2);
    CHECK(cache.FilesOf("xsystem4_rancex", "10:21").empty());
    cache.Set("xsystem4", "1:2", {{"/g/Rance01/Rance01.ain", {"7:8", "RANCE01", "ランス01"}}});
    fs::create_directories(root);
    const fs::path file = root / "identified.json";
    CHECK(cache.Save(file.string()));
    Cores::IdentifiedCache again;
    CHECK(again.Load(file.string()));
    CHECK(again.Find("xsystem4", "/g/Rance01/Rance01.ain").value_or(Cores::Identified{}).id == "RANCE01");
    CHECK(again.Text() == cache.Text());
    CHECK(!fs::exists(root / "identified.json.new"));
    Write(root / "game.ain", "12345");
    const std::string stamp = Cores::FileStamp((root / "game.ain").string());
    CHECK(stamp.rfind("5:", 0) == 0);
    CHECK(Cores::FileStamp((root / "none.ain").string()).empty());
}

void TestChoosing(const fs::path& root) {
    Cores::CoreManifest upstream, rancex, ppsspp, flycast;
    std::string error;
    CHECK(Cores::ParseCoreJson(Manifest("xsystem4"), upstream, error));
    CHECK(Cores::ParseCoreJson(Manifest("xsystem4_rancex"), rancex, error));
    ppsspp.id = "ppsspp", ppsspp.key = "psp", ppsspp.app = "ppsspp-reader", ppsspp.types = {"iso", "cso"};
    flycast.id = "flycast", flycast.key = "dc", flycast.app = "flycast-reader", flycast.types = {"gdi", "cdi"};
    const std::vector<const Cores::CoreManifest*> cores{&upstream, &rancex, &ppsspp, &flycast};

    Write(root / "RanceX/Rance10.ain", "x");
    Write(root / "Rance01/Rance01.ain", "x");
    const Cores::GameFile x{(root / "RanceX/Rance10.ain").string(), (root / "RanceX/Rance10.ain").string(),
                            Cores::FileStamp((root / "RanceX/Rance10.ain").string())};
    const Cores::GameFile one{(root / "Rance01/Rance01.ain").string(), (root / "Rance01/Rance01.ain").string(),
                              Cores::FileStamp((root / "Rance01/Rance01.ain").string())};

    // Each core accepts only its own games when asked (as each xsystem4 core's identify does).
    std::vector<std::size_t> asked;
    const auto ask_for = [&](const Cores::GameFile& file) {
        return [&asked, &file](std::size_t core) {
            asked.push_back(core);
            const bool is_x = file.path.find("Rance10") != std::string::npos;
            return core == 1 ? is_x : !is_x;
        };
    };
    Cores::IdentifiedCache empty;
    CHECK(Cores::ChooseCore(cores, "xsystem4", x, "", empty, ask_for(x)) == 1u);
    CHECK((asked == std::vector<std::size_t>{0, 1}));
    asked.clear();
    CHECK(Cores::ChooseCore(cores, "reader-home-system4", one, "", empty, ask_for(one)) == 0u);
    CHECK((asked == std::vector<std::size_t>{0}));
    // A file opened by itself: the cores that take its type.
    asked.clear();
    CHECK(Cores::ChooseCore(cores, "", x, "", empty, ask_for(x)) == 1u);

    // The cache answers without loading a core, while the file is the same.
    Cores::IdentifiedCache cache;
    cache.Set("xsystem4_rancex", "c", {{x.canonical, {x.stamp, "RANCE10", ""}}, {one.canonical, {one.stamp, "", ""}}});
    cache.Set("xsystem4", "c", {{one.canonical, {one.stamp, "RANCE01", ""}}, {x.canonical, {x.stamp, "", ""}}});
    asked.clear();
    CHECK(Cores::ChooseCore(cores, "xsystem4", x, "", cache, ask_for(x)) == 1u);
    CHECK(Cores::ChooseCore(cores, "xsystem4", one, "", cache, ask_for(one)) == 0u);
    CHECK(asked.empty());
    Cores::GameFile changed = x;
    changed.stamp = "1:1";
    CHECK(Cores::ChooseCore(cores, "xsystem4", changed, "", cache, ask_for(changed)) == 1u);
    CHECK(!asked.empty()); // asked again: the file is not the one the cache knows
    // With no stamp check and no loading (the shelf's line), the cache still names the core.
    asked.clear();
    CHECK(Cores::ChooseCore(cores, "xsystem4", changed, "", cache, {}, {false, false}) == 1u);
    CHECK(asked.empty());
    // Nothing known and nothing to ask: the first core.
    CHECK(Cores::ChooseCore(cores, "xsystem4", x, "", empty, {}, {false, false}) == 0u);

    // The core stored with the library entry comes first, while it is installed.
    CHECK(Cores::ChooseCore(cores, "xsystem4", one, "xsystem4_rancex", cache, ask_for(one)) == 1u);
    CHECK(Cores::ChooseCore(cores, "xsystem4", one, "gone", cache, ask_for(one)) == 0u);

    // One candidate: no question.
    const Cores::GameFile disc{(root / "game.iso").string(), {}, {}};
    asked.clear();
    CHECK(Cores::ChooseCore(cores, "", disc, "", empty, ask_for(disc)) == 2u);
    CHECK(asked.empty());
    CHECK(!Cores::ChooseCore(cores, "", Cores::GameFile{(root / "game.nsp").string(), {}, {}}, "", empty).has_value());
    CHECK(!Cores::ChooseCore(cores, "eden-reader", x, "", empty).has_value());
}

void TestGameFolders(const fs::path& root) {
    // A home with Games and ES-DE's ROMs, a drive with EmuDeck's folder, a card under a media
    // folder with Games, Batocera's roms, and a link to a folder already listed.
    const fs::path home = root / "home", drive = root / "D", media = root / "media", fixed = root / "userdata-roms";
    for (const fs::path& made : {home / "Games" / "PS2", home / "ROMs", drive / "Emulation" / "roms",
                                 media / "card" / "Games", fixed}) {
        fs::create_directories(made);
    }
    std::error_code error;
    fs::create_directory_symlink(home / "Games", drive / "Games", error);
    const Cores::GamePlaces places{home, {drive}, {media}, {fixed}};
    const auto candidates = Cores::GameFolderCandidates(places);
    CHECK(std::find(candidates.begin(), candidates.end(), home / "retrodeck" / "roms") != candidates.end());
    CHECK(std::find(candidates.begin(), candidates.end(), media / "card" / "Emulation" / "roms") != candidates.end());
    const std::vector<fs::path> found = Cores::FoundGameFolders(places);
    const std::vector<fs::path> wanted{home / "Games", home / "ROMs", drive / "Emulation" / "roms",
                                       media / "card" / "Games", fixed};
    CHECK(found == wanted);
    CHECK(Cores::FoundGameFolders({}).empty());
}

} // namespace

int main() {
    const fs::path root = fs::temp_directory_path() / ("reader-cores-tests-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::remove_all(root);
    fs::create_directories(root);
    TestFileNames();
    TestFinding(root / "finding");
    TestManifest();
    TestScriptApi();
    TestCache(root / "cache");
    TestChoosing(root / "choosing");
    TestGameFolders(root / "folders");
    fs::remove_all(root);
    if (failures != 0) {
        std::fprintf(stderr, "%d checks failed\n", failures);
        return 1;
    }
    std::printf("reader-cores-tests: all checks passed\n");
    return 0;
}
