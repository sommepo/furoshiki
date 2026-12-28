// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Cores to download and the folder they are installed in: the cases of shared/testdata/cores.json
// and core_folders.json.

#include <algorithm>
#include <filesystem>
#include <random>
#include "cores/core_folder.h"
#include "cores/core_index.h"
#include "cores/ed25519.h"
#include "files/files.h"
#include "testdata/test_data.h"

using namespace Cores;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

const json& Cases() {
    static const json cases = SharedCases("cores");
    return cases;
}

json Plain(const IndexCore& core) {
    json releases = json::array();
    for (const Release& release : core.releases) {
        json platforms = json::object();
        for (const auto& [name, asset] : release.platforms) {
            platforms[name] = {asset.url, asset.size, asset.unpacked_size, asset.sha256};
        }
        releases.push_back({{"revision", release.revision}, {"api_version", release.api_version}, {"min_program", release.min_program},
                            {"upstream_version", release.upstream_version}, {"source_commit", release.source_commit},
                            {"notes", release.notes}, {"platforms", platforms}});
    }
    return {{"id", core.id}, {"console", core.console}, {"kind", core.kind}, {"name", core.name}, {"system", core.system},
            {"short_name", core.short_name}, {"licence", core.licence}, {"source_url", core.source_url},
            {"runs_on", core.runs_on}, {"saves_note", core.saves_note}, {"releases", releases}};
}

json Plain(const PackedCore& core) {
    const CoreManifest& manifest = core.manifest;
    return {{"id", manifest.id}, {"key", manifest.key}, {"name", manifest.name}, {"system", manifest.system},
            {"short", manifest.short_name}, {"revision", core.revision}, {"min_program", core.min_program},
            {"licence", core.licence}, {"source_url", core.source_url}, {"source_commit", core.source_commit},
            {"local", core.local}, {"game_id", manifest.game_id}};
}

std::vector<IndexCore> List() {
    std::string error;
    auto cores = ParseIndex(Cases().at("index").at("text").get<std::string>(), error);
    REQUIRE(cores);
    return *cores;
}

std::string FromHex(const std::string& hex) {
    std::string out;
    for (std::size_t i = 0; i < hex.size(); i += 2) {
        out += static_cast<char>(std::stoi(hex.substr(i, 2), nullptr, 16));
    }
    return out;
}

/// A folder for one test, removed after it.
struct Temporary {
    fs::path path = fs::temp_directory_path() / ("furoshiki-cores-" + std::to_string(std::random_device{}()));
    Temporary() { fs::create_directories(path); }
    ~Temporary() {
        std::error_code error;
        fs::remove_all(path, error);
    }
};

void Write(const fs::path& path, std::string_view bytes) {
    fs::create_directories(path.parent_path());
    REQUIRE(Files::WriteWhole(path, bytes));
}

/// What the folder holds, as the examples write it: "ps1=2", "ps1=?" and "ps1.disabled".
std::vector<std::string> Held(const fs::path& cores) {
    std::vector<std::string> held;
    for (const fs::directory_entry& entry : fs::directory_iterator(cores)) {
        std::string name = entry.path().filename().string();
        if (entry.is_directory()) {
            PackedCore core;
            const bool whole = CheckCore(entry.path().string(), name.substr(0, name.find('.')), "dev", core).empty();
            name += whole ? "=" + std::to_string(core.revision) : "=?";
        }
        held.push_back(name);
    }
    std::sort(held.begin(), held.end());
    return held;
}

} // namespace

TEST_CASE("The list of cores is read, newest release first", "[cores]") {
    json got = json::array();
    for (const IndexCore& core : List()) {
        got.push_back(Plain(core));
    }
    CHECK(got == Cases().at("index").at("cores"));
    for (const json& given : CasesOf(Cases(), "refused")) {
        std::string error;
        INFO(given);
        CHECK_FALSE(ParseIndex(given[0].get<std::string>(), error));
        CHECK(json(error) == given[1]);
    }
    for (const json& text : CasesOf(Cases(), "none")) {
        std::string error;
        const auto cores = ParseIndex(text.get<std::string>(), error);
        CHECK((cores && cores->empty()));
    }
}

TEST_CASE("A second list's cores replace the first's", "[cores]") {
    std::vector<IndexCore> base = List(), extra{base.at(1)};
    extra[0].system = "Extra";
    const std::vector<IndexCore> merged = MergeIndexes(base, extra);
    REQUIRE(merged.size() == base.size());
    CHECK(merged.back().id == extra[0].id);
    CHECK(merged.back().system == "Extra");
}

TEST_CASE("The release to install fits the device and the program", "[cores]") {
    const std::vector<IndexCore> cores = List();
    for (const json& given : CasesOf(Cases(), "pick")) {
        INFO(given);
        const auto core = std::find_if(cores.begin(), cores.end(), [&](const IndexCore& c) { return json(c.id) == given["core"]; });
        REQUIRE(core != cores.end());
        const Pick pick = PickRelease(*core, given["platform"].get<std::string>(), given["program"].get<std::string>());
        CHECK(json(pick.release != nullptr ? pick.release->revision : 0) == given["revision"]);
        CHECK((pick.asset != nullptr) == (pick.release != nullptr));
        CHECK(json(pick.needs_program) == given["needs"]);
    }
}

TEST_CASE("Versions are compared as releases and their previews", "[cores]") {
    for (const json& given : CasesOf(Cases(), "at_least")) {
        INFO(given);
        CHECK(json(ProgramAtLeast(given[0].get<std::string>(), given[1].get<std::string>())) == given[2]);
    }
    for (const json& given : CasesOf(Cases(), "supports")) {
        INFO(given);
        CHECK(json(SupportsCore(given[0].get<std::string>(), given[1].get<std::string>())) == given[2]);
    }
}

TEST_CASE("The space for a download and the limit of what it unpacks to", "[cores]") {
    for (const json& given : CasesOf(Cases(), "space")) {
        INFO(given);
        CHECK(json(SpaceNeeded(given[0], given[1])) == given[2]);
    }
    for (const json& given : CasesOf(Cases(), "batch_space")) {
        INFO(given);
        std::vector<Download> downloads;
        for (const json& one : given[0]) {
            downloads.push_back({one[0], one[1]});
        }
        CHECK(json(BatchSpaceNeeded(downloads)) == given[1]);
    }
    for (const json& given : CasesOf(Cases(), "unpacked_limit")) {
        INFO(given);
        CHECK(json(UnpackedLimit(given[0])) == given[1]);
    }
}

TEST_CASE("The list's signature is checked", "[cores]") {
    for (const json& given : CasesOf(Cases(), "signatures")) {
        INFO(given);
        CHECK(json(VerifyEd25519Hex(FromHex(given["message"]), given["signature"].get<std::string>(), given["key"].get<std::string>())) ==
              given["good"]);
    }
}

TEST_CASE("A core's folder is checked before it is used", "[cores]") {
    for (const json& given : CasesOf(Cases(), "check")) {
        INFO(given["what"]);
        const Temporary folder;
        if (given.contains("json")) {
            Write(folder.path / "core.json", given["json"].get<std::string>());
        }
        if (given["library"].get<bool>()) {
            Write(folder.path / CoreFileName("ps1"), "library");
        }
        std::string want = given.value("error", "");
        if (const std::size_t at = want.find("{library}"); at != want.npos) {
            want.replace(at, 9, CoreFileName("ps1"));
        }
        PackedCore core;
        CHECK(CheckCore(folder.path.string(), given["id"].get<std::string>(), given["program"].get<std::string>(), core) == want);
        if (want.empty()) {
            CHECK(Plain(core) == given["core"]);
        }
    }
    // A core with a pad of its own says all 16 buttons.
    PackedCore core;
    std::string error;
    const auto with_pad = [](const char* pad) { return R"({"format":1,"id":"a","key":"a","app":"a","android_pad":)" + std::string(pad) + "}"; };
    CHECK(ParsePackedCore(with_pad("[15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0]"), core, error));
    CHECK(core.android_pad.size() == 16);
    CHECK_FALSE(ParsePackedCore(with_pad("[1,2]"), core, error));
    CHECK_FALSE(ParsePackedCore(with_pad("[64,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0]"), core, error));
}

TEST_CASE("Ids that can name a folder", "[cores]") {
    const Temporary folder;
    const CoresFolder cores(folder.path.string());
    for (const json& given : CasesOf(Cases(), "ids")) {
        const std::string id = given[0];
        INFO(id);
        CHECK(json(UsableId(id)) == given[1]);
        if (!given[1].get<bool>()) {
            CHECK_FALSE(cores.Place(id).empty());
            CHECK_FALSE(cores.Remove(id).empty());
            CHECK_FALSE(cores.RollBack(id).empty());
            CHECK(cores.Pending(id).empty());
            CHECK_FALSE(cores.Previous(id));
            CHECK_FALSE(cores.CrashedLoading(id));
        }
    }
    CHECK(fs::is_empty(folder.path));
}

TEST_CASE("A zip's entries stay in the core's folder", "[cores]") {
    for (const json& given : CasesOf(Cases(), "zip")) {
        INFO(given["what"]);
        std::vector<ZipEntry> entries;
        for (const json& entry : given["entries"]) {
            entries.push_back({entry[0], entry[1]});
        }
        const ZipPlan plan = PlanUnpack(entries, given["cap"]);
        CHECK(plan.error == given.value("error", ""));
        CHECK(json(plan.paths) == given.value("paths", json::array()));
    }
    for (const json& given : CasesOf(Cases(), "core_json")) {
        INFO(given);
        CHECK(json(CoreJsonEntry(given[0].get<std::vector<std::string>>())) == given[1]);
    }
}

TEST_CASE("The cores folder after each change, also one that stopped half way", "[cores]") {
    for (const json& example : CasesOf(SharedCases("core_folders"), "examples")) {
        INFO(example["name"]);
        const Temporary folder;
        for (const std::string entry : example["before"]) {
            const std::size_t equals = entry.find('=');
            const fs::path at = folder.path / entry.substr(0, equals);
            if (equals == entry.npos) {
                Write(at, {});
            } else if (entry.ends_with("=?")) {
                Write(at / "partial", "x");
            } else {
                const std::string id = entry.substr(0, std::min(equals, entry.find('.')));
                Write(at / "core.json", json{{"format", 1}, {"id", id}, {"key", id}, {"app", id}, {"api_version", 1},
                                             {"revision", std::stoi(entry.substr(equals + 1))}}.dump());
                Write(at / CoreFileName(id), "library");
            }
        }
        const CoresFolder cores(folder.path.string());
        std::string act = example["act"];
        const bool loaded = act.ends_with("-loaded");
        act = act.substr(0, act.find('-'));
        if (act == "start") {
            cores.ApplyPending();
        } else {
            CHECK((act == "place" ? cores.Place("ps1", loaded) : act == "remove" ? cores.Remove("ps1", loaded) : cores.RollBack("ps1", loaded)) == "");
        }
        std::vector<std::string> after = example["after"];
        std::sort(after.begin(), after.end());
        CHECK(Held(folder.path) == after);
        const auto installed = cores.Installed();
        CHECK(json(installed.contains("ps1") ? installed.at("ps1").revision : 0) == example["installed"]);
    }
}
