// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The script store: the cases of shared/testdata/scripts.json, and a folder that scripts are
// installed in, with made-up scripts.

#include <filesystem>
#include <random>
#include <sstream>
#include "files/files.h"
#include "scripts/script_store.h"
#include "testdata/test_data.h"
#ifndef _WIN32
#include <sys/wait.h>
#include <unistd.h>
#endif

using namespace ScriptStore;
using nlohmann::json;
namespace fs = std::filesystem;

namespace {

const json& Cases() {
    static const json cases = SharedCases("scripts");
    return cases;
}

const std::string Pattern = "[A-Z]{4}-[0-9]{5}"; // the cases' own, which the first test compares
const std::string Game = "SLPM-65555";
const std::string Lua = Game + ".lua", Charset = Game + ".charset";
const std::string Old = "-- reader: title Made up\nlocal x = 1\n", New = Old + "local y = 2\n";
const std::string OldTable = "かきくけこ\n", NewTable = "あいうえお\n";
const std::map<std::string, std::string> OldFiles{{Lua, Old}, {Charset, OldTable}}, NewFiles{{Lua, New}, {Charset, NewTable}};

json Plain(const Entry& entry) {
    json data = json::array();
    for (const File& file : entry.data) {
        data.push_back({file.file, file.sha256, file.size});
    }
    return {{"id", entry.id}, {"script", entry.script.file}, {"sha256", entry.script.sha256}, {"size", entry.script.size},
            {"title", entry.title}, {"reads", entry.reads}, {"version", entry.version}, {"api", entry.api},
            {"data", data}, {"names", entry.names ? entry.names->file : ""}};
}

json Plain(const std::vector<Entry>& entries) {
    json out = json::array();
    for (const Entry& entry : entries) {
        out.push_back(Plain(entry));
    }
    return out;
}

File Listed(const std::string& name, const std::string& bytes) {
    return {name, Files::Sha256(bytes), static_cast<std::int64_t>(bytes.size())};
}

Entry EntryFor(const std::map<std::string, std::string>& files) {
    Entry entry;
    entry.id = Game;
    entry.script = Listed(Lua, files.at(Lua));
    if (files.contains(Charset)) {
        entry.data.push_back(Listed(Charset, files.at(Charset)));
    }
    return entry;
}

struct Disk {
    Disk() : path(fs::temp_directory_path() / ("scripts " + std::to_string(std::random_device{}()) + " 日本")) {}
    ~Disk() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    [[nodiscard]] Folder Open() const {
        const std::u8string text = path.u8string();
        Folder folder(std::string(text.begin(), text.end()), Pattern);
        folder.Recover();
        return folder;
    }
    [[nodiscard]] std::string Read(const std::string& name) const {
        return Files::Read(path / name).value_or("<none>");
    }
    void Write(const std::string& name, const std::string& bytes) const {
        fs::create_directories((path / name).parent_path());
        REQUIRE(Files::WriteWhole(path / name, bytes));
    }
    fs::path path;
};

} // namespace

TEST_CASE("Scripts: names of files", "[scripts]") {
    REQUIRE(Cases().at("pattern") == json(Pattern));
    for (const json& c : CasesOf(Cases(), "files")) {
        INFO(c);
        const auto id = IdOfFile(c[0].get<std::string>(), Pattern);
        CHECK((id ? json(*id) : json()) == c[1]);
    }
    for (const json& c : CasesOf(Cases(), "names_files")) {
        INFO(c);
        CHECK(IsNamesFile(c[0].get<std::string>()) == c[1]);
    }
    CHECK(TitleIdOf(Lua, Pattern) == Game);
    CHECK_FALSE(TitleIdOf(Charset, Pattern));
    // Where a game's ID is a word, documents and engine scripts are still no games.
    const std::string words = "[A-Za-z0-9_-]{4,32}";
    CHECK(TitleIdOf("RANCE10.lua", words) == "RANCE10");
    CHECK_FALSE(TitleIdOf("Readme.lua", words));
    CHECK_FALSE(TitleIdOf("engine-made-up.lua", words));
    CHECK(TitleIdOf("T-1234.lua", "(?=[A-Z-]*[0-9])[A-Z0-9][A-Z0-9-]{3,9}") == "T-1234");
    CHECK_FALSE(TitleIdOf(Lua, "[")); // not a pattern
}

TEST_CASE("Scripts: what a script says of itself", "[scripts]") {
    for (const json& c : CasesOf(Cases(), "api")) {
        INFO(c);
        CHECK(ApiOf(c[0].get<std::string>()) == c[1]);
    }
    for (const json& c : CasesOf(Cases(), "describe")) {
        INFO(c);
        const Description said = Describe(c["text"].get<std::string>());
        json buttons = json::array();
        std::istringstream words(said.buttons);
        for (std::string button; words >> button;) {
            buttons.push_back(button);
        }
        CHECK(json{{"what", c["what"]}, {"text", c["text"]}, {"title", said.title.empty() ? "ID" : said.title},
                   {"reads", said.reads}, {"version", said.version}, {"audio", said.audio}, {"touch", said.touch},
                   {"buttons", buttons}, {"console", said.console}} == c);
    }
    CHECK(Describe("\xEF\xBB\xBF-- reader: title marked\n").title == "marked");
}

TEST_CASE("Scripts: an engine script that reads every game of its console", "[scripts]") {
    CHECK(ConsoleReadBy("-- reader: console pc98\n-- reader: engine pc98\n-- reader: modules PC98\n") == "pc98");
    CHECK(ConsoleReadBy("-- reader: console system4\n-- reader: engine system4-sact2\n-- reader: modules SACT2 MsgLogManager\n").empty());
    CHECK(ConsoleReadBy("-- reader: console bgi\n-- reader: engine bgi\n").empty());
    CHECK(ConsoleReadBy("-- reader: console bgi\n-- reader: title A game\n-- reader: uses bgi\n").empty());
    CHECK(ConsoleReadBy("").empty());
}

TEST_CASE("Scripts: the published list", "[scripts]") {
    for (const json& c : CasesOf(Cases(), "index")) {
        INFO(c["what"]);
        std::string error;
        const auto index = ParseIndex(c["text"].get<std::string>(), Pattern, error);
        CHECK(index.has_value() != c.value("refused", false));
        CHECK(error.empty() == index.has_value());
        if (index) {
            CHECK(Plain(index->entries) == c["entries"]);
            CHECK(Plain(index->engines) == c["engines"]);
        }
    }
}

TEST_CASE("Scripts: the list's script against the app's", "[scripts]") {
    for (const json& c : CasesOf(Cases(), "state")) {
        INFO(c);
        const auto text = [&](const char* key) {
            return c.contains(key) ? std::optional(c[key].get<std::string>()) : std::nullopt;
        };
        const auto recorded = text("recorded");
        const State state = StateOf(c.value("api", 1), Files::Sha256(*text("list")), text("user"), text("bundled"),
                                    recorded ? Files::Sha256(*recorded) : "");
        static constexpr const char* Names[] = {"not installed", "installed", "update", "own", "too new"};
        CHECK(json(Names[static_cast<int>(state)]) == c["says"]);
    }
}

TEST_CASE("Scripts: installing, updating and removing", "[scripts]") {
    const Disk disk; // the folder is made when first needed
    const Folder folder = disk.Open();
    const Entry entry = EntryFor(OldFiles);

    CHECK_FALSE(folder.Install(entry, {{Lua, New}, {Charset, OldTable}}).empty()); // not the list's file
    CHECK_FALSE(folder.Install(entry, {{Lua, Old}}).empty());                      // a file not fetched
    Entry other = entry;
    other.data[0].file = "SLPM-66666.charset";
    CHECK_FALSE(folder.Install(other, {{Lua, Old}, {"SLPM-66666.charset", OldTable}}).empty());
    Entry newer_app = entry;
    newer_app.api = Api + 1;
    CHECK_FALSE(folder.Install(newer_app, OldFiles).empty());
    CHECK_FALSE(folder.Script(Game));
    CHECK_FALSE(fs::exists(disk.path));

    CHECK(folder.Install(entry, OldFiles) == "");
    CHECK(folder.Script(Game) == Old);
    CHECK(disk.Read(Charset) == OldTable);
    CHECK(folder.Recorded(Game) == Files::Sha256(Old));

    CHECK(folder.Install(EntryFor(NewFiles), NewFiles) == "");
    CHECK(folder.Script(Game) == New);
    CHECK(disk.Read(Charset) == NewTable);
    CHECK(folder.Recorded(Game) == Files::Sha256(New));
    CHECK_FALSE(fs::exists(disk.path / ".update"));

    CHECK(folder.Remove(Game));
    CHECK_FALSE(folder.Script(Game));
    CHECK_FALSE(fs::exists(disk.path / Charset));
    CHECK(folder.Recorded(Game).empty());
    CHECK_FALSE(folder.Remove(Game));
}

TEST_CASE("Scripts: an update that fails or stops half way leaves everything as it was", "[scripts]") {
    const Disk disk;
    REQUIRE(disk.Open().Install(EntryFor(OldFiles), OldFiles) == "");
    // An app of an earlier version wrote the record with other white space, and another game's entry.
    json record = json::parse(disk.Read(".installed.json"));
    record["SLPM-66666"] = {{"sha256", "x"}, {"data", json::array()}};
    disk.Write(".installed.json", record.dump(4));
    const Entry update = EntryFor(NewFiles);
    const auto as_before = [&] {
        const Folder started = disk.Open();
        CHECK(disk.Read(Lua) == Old);
        CHECK(disk.Read(Charset) == OldTable);
        CHECK(json::parse(disk.Read(".installed.json")) == record);
        CHECK_FALSE(fs::exists(disk.path / ".update"));
        CHECK(started.Recorded(Game) == Files::Sha256(Old));
    };
    const auto stage = [&] {
        disk.Write(".update/new/" + Charset, NewTable);
        disk.Write(".update/new/" + Lua, New);
        fs::create_directories(disk.path / ".update/old");
    };
    const auto journal = [&](bool done, json added = json::array(), json before = nullptr) {
        disk.Write(".update/journal.json", json{{"id", Game}, {"files", {Charset, Lua}}, {"added", added},
                                                {"record_before", before}, {"done", done}}.dump());
    };
    const auto switch_in = [&](const std::string& name) {
        fs::rename(disk.path / name, disk.path / ".update/old" / name);
        fs::rename(disk.path / ".update/new" / name, disk.path / name);
    };

    SECTION("a step fails") {
        for (const std::string step : {"switch:" + Charset, "switch:" + Lua, std::string("record")}) {
            INFO(step);
            Folder::test_fault = [&](std::string_view asked) { return asked == step; };
            const std::string problem = disk.Open().Install(update, NewFiles);
            Folder::test_fault = nullptr;
            CHECK_FALSE(problem.empty());
            as_before();
        }
    }
    SECTION("the record cannot be written") {
        fs::rename(disk.path / ".installed.json", disk.path / "aside");
        fs::create_directories(disk.path / ".installed.json/in the way");
        CHECK_FALSE(disk.Open().Install(update, NewFiles).empty());
        fs::remove_all(disk.path / ".installed.json");
        fs::rename(disk.path / "aside", disk.path / ".installed.json");
        as_before();
    }
    SECTION("stopped while the new files were being staged") {
        stage();
        as_before();
    }
    SECTION("stopped after the data file was switched") {
        stage();
        journal(false, json::array(), record[Game]);
        switch_in(Charset);
        as_before();
    }
    SECTION("stopped between a file's two renames") {
        stage();
        journal(false, json::array(), record[Game]);
        switch_in(Charset);
        fs::rename(disk.path / Lua, disk.path / ".update/old" / Lua);
        as_before();
    }
    SECTION("stopped after the record was written") {
        stage();
        journal(false, json::array(), record[Game]);
        switch_in(Charset);
        switch_in(Lua);
        json written = record;
        written[Game] = {{"sha256", Files::Sha256(New)}, {"data", {Charset}}};
        disk.Write(".installed.json", written.dump());
        as_before();
    }
    SECTION("stopped once everything was in place") {
        stage();
        switch_in(Charset);
        switch_in(Lua);
        journal(true);
        (void)disk.Open();
        CHECK(disk.Read(Lua) == New);
        CHECK(disk.Read(Charset) == NewTable);
        CHECK_FALSE(fs::exists(disk.path / ".update"));
    }
    SECTION("a new game's files are taken out again") {
        REQUIRE(disk.Open().Remove(Game));
        stage();
        journal(false, {Charset, Lua});
        fs::rename(disk.path / ".update/new" / Charset, disk.path / Charset);
        const Folder folder = disk.Open();
        CHECK_FALSE(fs::exists(disk.path / Charset));
        CHECK_FALSE(fs::exists(disk.path / Lua));
        CHECK_FALSE(fs::exists(disk.path / ".update"));
        CHECK(folder.Recorded(Game).empty());
    }
    SECTION("another console's install") {
        stage();
        journal(false, json::array(), record[Game]);
        switch_in(Charset);
        switch_in(Lua);
        const std::u8string text = disk.path.u8string();
        Folder(std::string(text.begin(), text.end()), "[A-Z]{4}[0-9]{5}").Recover();
        CHECK(disk.Read(Lua) == Old);
        CHECK(disk.Read(Charset) == OldTable);
    }
    SECTION("a journal that names files outside the folder") {
        disk.Write("../" + disk.path.filename().string() + " beside", "kept");
        const fs::path beside = disk.path.string() + " beside";
        journal(false, {"../" + beside.filename().string()});
        disk.Write(".update/journal.json", json{{"id", ""}, {"files", {"../" + beside.filename().string()}},
                                                {"added", {"../" + beside.filename().string()}}}.dump());
        as_before();
        CHECK(fs::remove(beside));
    }
}

#ifndef _WIN32
TEST_CASE("Scripts: two processes that install at once", "[scripts]") {
    const Disk disk;
    constexpr int Count = 60;
    const auto install = [&](const std::string& letters) {
        bool whole = true;
        for (int i = 0; i < Count; ++i) {
            const std::string id = letters + "-" + std::to_string(10000 + i);
            Entry entry;
            entry.id = id;
            entry.script = Listed(id + ".lua", New);
            whole = disk.Open().Install(entry, {{id + ".lua", New}}).empty() && whole;
        }
        return whole;
    };
    const pid_t other = fork();
    REQUIRE(other >= 0);
    if (other == 0) {
        _exit(install("SLPS") ? 0 : 1);
    }
    CHECK(install("SLPM"));
    int status = -1;
    REQUIRE(waitpid(other, &status, 0) == other);
    CHECK(status == 0);
    const json record = json::parse(disk.Read(".installed.json"));
    CHECK(record.size() == 2 * Count);
    int scripts = 0;
    for (const auto& [id, entry] : record.items()) {
        scripts += disk.Read(id + ".lua") == New;
    }
    CHECK(scripts == 2 * Count);
}
#endif

TEST_CASE("Scripts: a game's names dictionary comes with its script", "[scripts]") {
    const Disk disk;
    const Folder folder = disk.Open();
    const std::string names = "PK made-up names", file = "names-made-up.zip";
    Entry entry = EntryFor({{Lua, Old}});
    CHECK_FALSE(folder.NeedsNames(entry));
    CHECK_FALSE(folder.InstallNames(entry, names).empty());
    entry.names = Listed(file, names);
    CHECK(folder.Install(entry, {{Lua, Old}}) == ""); // the names could not be fetched
    CHECK(folder.NeedsNames(entry));
    CHECK_FALSE(folder.InstallNames(entry, "other").empty());
    CHECK(folder.InstallNames(entry, names) == "");
    CHECK_FALSE(folder.NeedsNames(entry));
    fs::remove(disk.path / file);
    CHECK(folder.Install(entry, {{Lua, Old}, {file, names}}) == "");
    CHECK_FALSE(folder.NeedsNames(entry));
}

TEST_CASE("Scripts: files the user chose", "[scripts]") {
    const Disk disk;
    const Folder folder = disk.Open();
    REQUIRE(folder.Install(EntryFor(NewFiles), NewFiles) == "");
    const auto taken = folder.InstallFiles({{Lua, Old},
                                            {Charset, OldTable},
                                            {"my script.lua", Old},
                                            {"SLPM-66666.lua", "\xFF\xFE\x01"},
                                            {"SLPM-66667.lua", "-- reader: api 99\n"},
                                            {"SLPM-66668.lua", std::string(ScriptMax + 1, ' ')},
                                            {"SLPM-66668.charset", std::string(ScriptMax + 1, ' ')}});
    CHECK(taken.installed == std::vector{Game});
    REQUIRE(taken.problems.size() == 4);
    CHECK(taken.problems[0].starts_with("my script.lua: "));
    CHECK(taken.problems[1].starts_with("SLPM-66666.lua: "));
    CHECK(taken.problems[2].starts_with("SLPM-66667.lua: "));
    CHECK(taken.problems[3].starts_with("SLPM-66668.lua: "));
    CHECK(disk.Read(Lua) == Old);
    CHECK(disk.Read(Charset) == OldTable);
    CHECK_FALSE(folder.Script("SLPM-66666"));
    CHECK(folder.Recorded(Game).empty()); // the user's own now
}
