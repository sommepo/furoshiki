// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "scripts/script_store.h"

#include <algorithm>
#include <mutex>
#include <regex>
#include <nlohmann/json.hpp>
#include "files/files.h"
#include "reader/core/script_header.h"
#include "text/unicode.h"

namespace ScriptStore {

namespace {

using nlohmann::json;
namespace fs = std::filesystem;

/// The list's own format. A later one is refused rather than half understood.
constexpr int IndexFormat = 1;
constexpr const char* RecordName = ".installed.json";
// An install's work folder inside the scripts folder (Folder::Switch).
constexpr const char* WorkName = ".update";
constexpr const char* JournalName = ".update/journal.json";

// Held while the folder is changed (ChangeLock).
constexpr const char* LockName = ".installed.lock";

/// One change of the scripts folder at a time, whichever Folder object and process asks: two that
/// ran together would undo each other's install and lose entries of the record.
class ChangeLock {
public:
    explicit ChangeLock(const fs::path& folder, bool wait = true) : here(Mutex(), std::defer_lock) {
        if (wait) {
            here.lock();
        } else if (!here.try_lock()) {
            return;
        }
        std::error_code ignored;
        fs::create_directories(folder, ignored);
        others.emplace(folder / LockName, wait);
    }
    [[nodiscard]] bool Held() const { return others && others->Held(); }

private:
    static std::mutex& Mutex() {
        static std::mutex lock;
        return lock;
    }
    std::unique_lock<std::mutex> here;
    std::optional<Files::ProcessLock> others;
};

/// Whether a name of an install's journal is a file beside the scripts: of any console's game, as
/// the console may have changed since the install.
bool IsBeside(std::string_view name) {
    return !name.empty() && name.front() != '.' && name.find("..") == std::string_view::npos &&
           name.find_first_of("/\\:") == std::string_view::npos;
}

/// Letters, digits and `extra`; not empty.
bool Plain(std::string_view text, std::string_view extra, bool capitals) {
    return !text.empty() && std::ranges::all_of(text, [&](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (capitals && c >= 'A' && c <= 'Z') ||
               extra.find(c) != std::string_view::npos;
    });
}

/// A name in lower case that does not begin with a hyphen: an engine's or a title's.
bool IsKey(std::string_view text) {
    return Plain(text, "-", false) && text.front() != '-';
}

bool IsId(std::string_view id, const std::string& id_pattern) {
    // The pattern changes with the console at run time, and is the same for a whole list.
    thread_local std::string pattern;
    thread_local std::optional<std::regex> form;
    if (!form || pattern != id_pattern) {
        pattern = id_pattern;
        try {
            form.emplace(id_pattern);
        } catch (const std::regex_error&) {
            form.reset();
        }
    }
    return form && std::regex_match(id.begin(), id.end(), *form);
}

bool IsUtf8(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const std::size_t start = at;
        if (Text::Next(text, at) == U'\uFFFD' && text.substr(start, at - start) != "\xEF\xBF\xBD") {
            return false;
        }
    }
    return true;
}

// ---- JSON of any shape, read without exceptions ----

const json& Member(const json& object, std::string_view key) {
    static const json none;
    const auto found = object.is_object() ? object.find(key) : object.end();
    return object.is_object() && found != object.end() ? *found : none;
}

std::string TextOf(const json& value) {
    return value.is_string() ? Text::Trimmed(value.get_ref<const std::string&>()) : std::string();
}

std::int64_t NumberOf(const json& value, std::int64_t otherwise) {
    return value.is_number() ? static_cast<std::int64_t>(std::clamp(value.get<double>(), -1e15, 1e15)) : otherwise;
}

int ApiIn(const json& entry) {
    return static_cast<int>(std::clamp<std::int64_t>(NumberOf(Member(entry, "api"), 1), 0, 1'000'000));
}

json ReadObject(const fs::path& path) {
    const auto text = Files::Read(path);
    json read = text ? json::parse(*text, nullptr, false) : json();
    return read.is_object() ? read : json::object();
}

std::string Dump(const json& value) {
    return value.dump(2, ' ', false, json::error_handler_t::replace);
}

std::optional<File> FileOf(const json& object) {
    File file{TextOf(Member(object, "file")), Text::Lower(TextOf(Member(object, "sha256"))),
              NumberOf(Member(object, "size"), -1)};
    if (file.sha256.size() != 64 || file.size < 0) {
        return std::nullopt;
    }
    return file;
}

/// What stops `bytes` from being the file the list names, or nothing.
std::string Mismatch(const File& wanted, std::string_view bytes) {
    if (static_cast<std::int64_t>(bytes.size()) != wanted.size || Files::Sha256(bytes) != wanted.sha256) {
        return wanted.file + " changed while it was downloading. Refresh the list and try again";
    }
    return {};
}

} // namespace

// ---- Names ----

std::optional<std::string> TitleIdOf(std::string_view file_name, const std::string& id_pattern) {
    // An engine script reads many games and is no game's own, whatever the pattern lets through.
    if (!file_name.ends_with(".lua") || file_name.starts_with("engine-")) {
        return std::nullopt;
    }
    std::string id(file_name.substr(0, file_name.size() - 4));
    // Documents beside the scripts, where a game's ID is a word (a PC engine's).
    static constexpr std::string_view Documents[] = {"readme", "license", "licence", "copying", "notice", "changelog"};
    if (!IsId(id, id_pattern) || std::ranges::find(Documents, Text::Lower(id)) != std::end(Documents)) {
        return std::nullopt;
    }
    return id;
}

bool IsEngineId(std::string_view id) {
    return id.starts_with("engine-") && IsKey(id.substr(7));
}

bool IsNamesFile(std::string_view name) {
    return name.starts_with("names-") && name.ends_with(".zip") && name.size() > 10 &&
           IsKey(name.substr(6, name.size() - 10));
}

std::optional<std::string> IdOfFile(std::string_view name, const std::string& id_pattern) {
    const std::size_t dot = name.find('.');
    if (dot == std::string_view::npos || !Plain(name.substr(dot + 1), "_-.", true) || name.back() == '.' ||
        name.find("..") != std::string_view::npos) {
        return std::nullopt;
    }
    std::string id(name.substr(0, dot));
    if (!IsEngineId(id) && !TitleIdOf(id + ".lua", id_pattern)) {
        return std::nullopt;
    }
    return id;
}

// ---- What a script says of itself ----

Description Describe(std::string_view source) {
    const auto said = [source](std::string_view key) { return Text::Trimmed(Reader::Header::Value(source, key)); };
    Description out{said("title"), said("reads"), said("version"), Text::Lower(said("audio")),
                    Text::Lower(said("touch")), Text::Lower(said("buttons")), Text::Lower(said("console"))};
    if (out.touch != "game" && out.touch != "press") {
        out.touch.clear();
    }
    return out;
}

std::string ConsoleReadBy(std::string_view source) {
    const auto said = [source](std::string_view key) { return Text::Lower(Text::Trimmed(Reader::Header::Value(source, key))); };
    const std::string console = said("console");
    return !said("engine").empty() && said("modules") == console ? console : std::string();
}

int ApiOf(std::string_view source) {
    return Reader::Header::Version(source, "api");
}

// ---- The list ----

std::optional<Index> ParseIndex(std::string_view text, const std::string& id_pattern, std::string& error) {
    const json root = json::parse(text, nullptr, false);
    if (!root.is_object()) {
        error = "Couldn't read the list of game scripts. Try again later";
        return std::nullopt;
    }
    if (const std::int64_t format = NumberOf(Member(root, "format"), 0); format < 1 || format > IndexFormat) {
        error = "The list of game scripts needs a newer version of this app (format " + std::to_string(format) + ")";
        return std::nullopt;
    }
    Index index;
    index.system = TextOf(Member(root, "system"));
    for (const json& object : Member(root, "scripts")) {
        Entry entry{TextOf(Member(object, "id")), TextOf(Member(object, "title")), TextOf(Member(object, "reads")),
                    TextOf(Member(object, "version")), ApiIn(object), {}, {}, {}};
        const auto script = FileOf(object);
        if (!script || entry.id.empty() || TitleIdOf(script->file, id_pattern) != entry.id) {
            continue;
        }
        entry.script = *script;
        const json& data = Member(object, "data");
        for (const json& value : data) {
            const auto file = FileOf(value);
            if (file && file->file != entry.script.file && IdOfFile(file->file, id_pattern) == entry.id) {
                entry.data.push_back(*file);
            }
        }
        if (entry.data.size() != data.size()) {
            continue; // a script without a file it needs is of no use
        }
        // Names that are not as they should be are left out: the script does without.
        if (const auto names = FileOf(Member(object, "names"));
            names && IsNamesFile(names->file) && names->size <= DataMax) {
            entry.names = names;
        }
        if (entry.title.empty()) {
            entry.title = entry.id;
        }
        index.entries.push_back(std::move(entry));
    }
    for (const json& object : Member(root, "engines")) {
        const std::string name = TextOf(Member(object, "engine"));
        const auto script = FileOf(object);
        if (script && IsKey(name) && script->file == "engine-" + name + ".lua") {
            index.engines.push_back({"engine-" + name, name, TextOf(Member(object, "reads")), {}, ApiIn(object),
                                     *script, {}, {}});
        }
    }
    return index;
}

State StateOf(int api, const std::string& sha256, const std::optional<std::string>& user,
              const std::optional<std::string>& bundled, const std::string& recorded) {
    if (api > Api) {
        return State::TooNew;
    }
    if (user) {
        const std::string sha = Files::Sha256(*user);
        // Installed from the list and not changed since: the list has moved on.
        return sha == sha256 ? State::Installed : sha == recorded ? State::Update : State::Own;
    }
    if (bundled) {
        return Files::Sha256(*bundled) == sha256 ? State::Installed : State::Update;
    }
    return State::NotInstalled;
}

// ---- The user's folder ----

Folder::Folder(std::string path_, std::string id_pattern_)
    : path(std::move(path_)), id_pattern(std::move(id_pattern_)) {}

void Folder::Recover() const {
    if (Files::Exists(Files::PathOf(path) / WorkName)) {
        // Where the lock is taken an install is running, and what is there is its work.
        if (const ChangeLock lock{Files::PathOf(path), false}; lock.Held()) {
            Undo();
        }
    }
}

/// Undoes an install that did not finish and removes its work folder. With the install lock held.
void Folder::Undo() const {
    const fs::path folder = Files::PathOf(path), work = folder / WorkName;
    std::error_code ignored;
    const json journal = ReadObject(folder / JournalName);
    if (!journal.empty() && Member(journal, "done") != json(true)) {
        // The switch began and did not finish: every file goes back to what it was.
        const json& added = Member(journal, "added");
        for (const json& value : Member(journal, "files")) {
            const std::string name = TextOf(value);
            if (!IsBeside(name)) {
                continue;
            }
            const fs::path file = Files::PathOf(name);
            if (Files::Exists(work / "old" / file)) {
                fs::rename(work / "old" / file, folder / file, ignored);
            } else if (!Files::Exists(work / "new" / file) && std::ranges::find(added, value) != added.end()) {
                fs::remove(folder / file, ignored); // the new file, where there was none before
            }
        }
        // The record says what it said before, whether or not the new entry was written.
        const std::string id = TextOf(Member(journal, "id"));
        const json& before = Member(journal, "record_before");
        json record = ReadObject(folder / RecordName);
        if (!id.empty() && Member(record, id) != before) {
            if (before.is_object()) {
                record[id] = before;
            } else {
                record.erase(id);
            }
            (void)Write(RecordName, Dump(record));
        }
    }
    // Without a journal nothing was switched; with a finished one everything was.
    fs::remove_all(work, ignored);
}

std::optional<std::string> Folder::Script(const std::string& id) const {
    return Files::Read(Files::PathOf(path) / Files::PathOf(id + ".lua"));
}

std::string Folder::Recorded(const std::string& id) const {
    return TextOf(Member(Member(ReadObject(Files::PathOf(path) / RecordName), id), "sha256"));
}

std::string Folder::Write(const std::string& name, std::string_view bytes) const {
    const fs::path folder = Files::PathOf(path);
    std::error_code error;
    fs::create_directories(folder, error);
    if (!fs::is_directory(folder, error)) {
        return "Couldn't create the folder " + path;
    }
    return Files::WriteWhole(folder / Files::PathOf(name), bytes) ? "" : "Couldn't write " + name;
}

std::string Folder::Install(const Entry& entry, const std::map<std::string, std::string>& files) const {
    if (entry.api > Api) {
        return "This game script needs a newer version of this app";
    }
    std::vector<File> wanted = entry.data;
    wanted.push_back(entry.script);
    for (const File& file : wanted) {
        const auto found = files.find(file.file);
        if (found == files.end()) {
            return "Couldn't download " + file.file + ". Try again";
        }
        if (IdOfFile(file.file, id_pattern) != entry.id) {
            return file.file + " is not a file of " + entry.id;
        }
        if (std::string problem = Mismatch(file, found->second); !problem.empty()) {
            return problem;
        }
    }
    if (const std::string& source = files.at(entry.script.file); !IsUtf8(source) || ApiOf(source) > Api) {
        return entry.script.file + " isn't a game script this app can run";
    }
    {
        const ChangeLock lock{Files::PathOf(path)};
        Undo();
        std::string problem = Switch(entry, files);
        // After a failure this puts everything back; after a success only the work folder is left.
        Undo();
        if (!problem.empty()) {
            return problem;
        }
    }
    // Without its names the script is installed all the same: they are fetched again with the list.
    if (entry.names) {
        if (const auto names = files.find(entry.names->file); names != files.end()) {
            (void)InstallNames(entry, names->second);
        }
    }
    return {};
}

/// Stages a whole revision, then switches it in, so that the folder never has a new data file
/// beside the old script, or a record that names another revision than the files:
///   .update/new/<file>    every file of the new revision
///   .update/journal.json  which files, which of them are new, the record's entry before
///   .update/old/<file>    each file as it was, moved there as its new one takes its place
/// After a failure at any step, or a stop, Undo puts the files and the record back, the user's own
/// changes to them included.
std::string Folder::Switch(const Entry& entry, const std::map<std::string, std::string>& files) const {
    const fs::path folder = Files::PathOf(path), work = folder / WorkName;
    std::error_code error;
    fs::create_directories(work / "new", error);
    fs::create_directories(work / "old", error);
    if (!Files::Exists(work / "new") || !Files::Exists(work / "old")) {
        return "Couldn't create a folder in " + path;
    }
    // The data first, the script last.
    json data = json::array();
    for (const File& file : entry.data) {
        data.push_back(file.file);
    }
    json names = data;
    names.push_back(entry.script.file);
    json added = json::array();
    for (const std::string name : names) {
        if (!Files::WriteWhole(work / "new" / Files::PathOf(name), files.at(name))) {
            return "Couldn't write " + name;
        }
        if (!Files::Exists(folder / Files::PathOf(name))) {
            added.push_back(name);
        }
    }
    json record = ReadObject(folder / RecordName);
    json journal{{"id", entry.id}, {"files", names}, {"added", added},
                 {"record_before", Member(record, entry.id)}, {"done", false}};
    if (std::string problem = Write(JournalName, Dump(journal)); !problem.empty()) {
        return problem;
    }
    for (const std::string name : names) {
        const fs::path file = Files::PathOf(name);
        if (Files::Exists(folder / file)) {
            fs::rename(folder / file, work / "old" / file, error);
            if (error) {
                return "Couldn't replace " + name + ". Close anything using it and try again";
            }
        }
        const bool fault = test_fault && test_fault("switch:" + name);
        if (!fault) {
            fs::rename(work / "new" / file, folder / file, error);
        }
        if (fault || error) {
            return "Couldn't write " + name;
        }
    }
    record[entry.id] = {{"sha256", entry.script.sha256}, {"data", data}};
    if (test_fault && test_fault("record")) {
        return std::string("Couldn't write ") + RecordName;
    }
    if (std::string problem = Write(RecordName, Dump(record)); !problem.empty()) {
        return problem;
    }
    journal["done"] = true;
    if (!Write(JournalName, Dump(journal)).empty()) {
        // Everything is in place, and without a journal Undo leaves it so.
        fs::remove(folder / JournalName, error);
        if (Files::Exists(folder / JournalName)) {
            return std::string("Couldn't write ") + JournalName;
        }
    }
    return {};
}

bool Folder::NeedsNames(const Entry& entry) const {
    if (!entry.names) {
        return false;
    }
    const auto bytes = Files::Read(Files::PathOf(path) / Files::PathOf(entry.names->file));
    return !bytes || !Mismatch(*entry.names, *bytes).empty();
}

std::string Folder::InstallNames(const Entry& entry, const std::string& bytes) const {
    if (!entry.names) {
        return entry.id + " has no names dictionary";
    }
    std::string problem = Mismatch(*entry.names, bytes);
    return problem.empty() ? Write(entry.names->file, bytes) : problem;
}

Folder::Taken Folder::InstallFiles(const std::vector<std::pair<std::string, std::string>>& files) const {
    const ChangeLock lock{Files::PathOf(path)};
    const fs::path record_path = Files::PathOf(path) / RecordName;
    json record = ReadObject(record_path);
    const std::size_t recorded = record.size();
    Taken taken;
    for (const auto& [name, bytes] : files) {
        const auto id = IdOfFile(name, id_pattern);
        const bool script = name.ends_with(".lua");
        std::string problem;
        if (!id) {
            problem = name + ": not a game script. Name it after its game's ID, for example SLPM-65555.lua";
        } else if (static_cast<std::int64_t>(bytes.size()) > (script ? ScriptMax : DataMax)) {
            problem = name + ": too large";
        } else if (script && (IsEngineId(*id) || !IsUtf8(bytes))) {
            problem = name + ": not a game script (it must be UTF-8 text)";
        } else if (script && ApiOf(bytes) > Api) {
            problem = name + ": needs a newer version of this app";
        } else {
            problem = Write(name, bytes);
        }
        if (!problem.empty()) {
            taken.problems.push_back(std::move(problem));
        } else if (script) {
            taken.installed.push_back(*id);
            record.erase(*id); // the user's own now
        }
    }
    if (record.size() != recorded) {
        (void)Write(RecordName, Dump(record));
    }
    return taken;
}

bool Folder::Remove(const std::string& id) const {
    const ChangeLock lock{Files::PathOf(path)};
    const fs::path folder = Files::PathOf(path);
    std::error_code error;
    json record = ReadObject(folder / RecordName);
    for (const json& value : Member(Member(record, id), "data")) {
        if (const std::string name = TextOf(value); IdOfFile(name, id_pattern) == id) {
            fs::remove(folder / Files::PathOf(name), error);
        }
    }
    const bool had = fs::remove(folder / Files::PathOf(id + ".lua"), error);
    if (record.erase(id) > 0) {
        (void)Write(RecordName, Dump(record));
    }
    return had;
}

} // namespace ScriptStore
