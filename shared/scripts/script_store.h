// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Game scripts to install: the list a console's scripts are published with (index.json, made by
// tools/scripts-index.py), what a script says of itself, how the list's script compares with what
// is installed, and installing and removing one in the user's scripts folder. Nothing here goes on
// the network: the app fetches the list and the files and hands them over.
//
// `id_pattern` is how the consoles in question write a game's ID, as a regular expression
// (Reader::ConsoleTraits::GameIdPattern, Console.GAME_ID).

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace ScriptStore {

/// The version of what `reader.*` offers a script. A script says which it needs with the line
/// `-- reader: api N`; one without it needs 1. 2 added reader.progress with mem.w8/w16/w32;
/// 3 reader.action, mem.w64 and a layout's `screen`.
inline constexpr int Api = 3;

/// More than any script or data file needs: a larger file the user chose is not taken.
inline constexpr std::int64_t ScriptMax = 1 << 20;
inline constexpr std::int64_t DataMax = 16 << 20;

// ---- Names ----

/// The game ID a script file is for ("<ID>.lua"), or nothing when it is no game's script: an
/// engine's, or a document such as README beside the scripts.
[[nodiscard]] std::optional<std::string> TitleIdOf(std::string_view file_name, const std::string& id_pattern);

/// Whether `id` is an engine script's: "engine-<name>", in lower-case letters, digits and hyphens.
[[nodiscard]] bool IsEngineId(std::string_view id);

/// Whether `name` is a names dictionary's file: "names-<title>.zip", the title in lower case.
[[nodiscard]] bool IsNamesFile(std::string_view name);

/// The game or engine script a file belongs to: "<ID>.lua" or a data file "<ID>.<name>", with no
/// folders. Nothing for any other name.
[[nodiscard]] std::optional<std::string> IdOfFile(std::string_view name, const std::string& id_pattern);

// ---- What a script says of itself (reader/core/script_header.h) ----

struct Description {
    std::string title;   ///< The game's name
    std::string reads;   ///< What of its text is read, in a line
    std::string version; ///< The version of the game it was written for
    std::string audio;   ///< "never", "ask" or "always": a card's audio for a game without voices
    std::string touch;   ///< "game" (it takes touches), "press" (taps press its buttons), or empty
    std::string buttons; ///< The buttons touch play still needs, with spaces between them
    std::string console; ///< The console's key, for a game whose ID does not tell it
};

/// What is not said is empty.
[[nodiscard]] Description Describe(std::string_view source);

/// The console whose games an engine script reads every one of: the one it names, when the only
/// module it asks for is the one that console's core gives to all its games ("console pc98" with
/// "modules PC98"). Empty for a script that reads some of them (AliceSoft's SACT2 games) or that
/// is a game's own. It tells which games are read before any was started; the script a running
/// game gets is Reader::ChooseScript's to say.
[[nodiscard]] std::string ConsoleReadBy(std::string_view source);

/// The Api a script says it needs.
[[nodiscard]] int ApiOf(std::string_view source);

// ---- The list ----

/// A file of the list: its name beside the list, its SHA-256 in lower-case hex, and its size.
struct File {
    std::string file;
    std::string sha256;
    std::int64_t size{};
};

/// One script in the list.
struct Entry {
    std::string id; ///< The game's ID, or an engine script's name ("engine-<name>")
    std::string title;
    std::string reads;
    std::string version;
    int api = 1;
    File script;
    std::vector<File> data;    ///< What it asks for with reader.data(name): "<ID>.<name>"
    std::optional<File> names; ///< The game's names dictionary (docs/titles.md), which games may share
};

struct Index {
    std::string system;
    std::vector<Entry> entries;
    /// The console's engine scripts. Each is compared, installed and recorded as a game's script
    /// is, but is no game.
    std::vector<Entry> engines;
};

/// Reads a list. Nothing, and `error` for the user, when it is not one this app understands. An
/// entry that is not whole is passed over.
[[nodiscard]] std::optional<Index> ParseIndex(std::string_view json, const std::string& id_pattern, std::string& error);

/// How the list's script compares with what the app has. Kotlin's ScriptStore.State has the same order.
enum class State {
    NotInstalled, ///< There is no script for the game
    Installed,    ///< What the app uses is the list's script, byte for byte
    Update,       ///< The one installed from the list, or that the app comes with, is another
    Own,          ///< The user wrote or changed the one in the folder: installing replaces it
    TooNew,       ///< The list's script needs a newer app
};

/// `user` is the script in the user's folder, `bundled` the one the app comes with, `recorded`
/// Folder::Recorded.
[[nodiscard]] State StateOf(int api, const std::string& sha256, const std::optional<std::string>& user,
                            const std::optional<std::string>& bundled, const std::string& recorded);

// ---- The user's folder ----

/**
 * The user's scripts folder, with a record of what was installed from the list (.installed.json:
 * {"<ID>": {"sha256": "...", "data": ["<ID>.charset"]}}). Objects of the same folder may be used
 * from several threads and processes. The functions that give text give what went wrong, for the user, or nothing.
 */
class Folder {
public:
    Folder(std::string path, std::string id_pattern);

    /// Undoes an install that an earlier run left unfinished. An app does this when it opens the
    /// folder. It does not wait for an install that is running, which needs none.
    void Recover() const;

    [[nodiscard]] std::optional<std::string> Script(const std::string& id) const;
    /// The SHA-256 the game's script had when it was installed from the list, or empty.
    [[nodiscard]] std::string Recorded(const std::string& id) const;

    /// Installs the list's script and its data files; `files` has the bytes of each by name. Every
    /// file is checked against the list before anything is written. The script, its data files and
    /// the record change together or not at all. The names dictionary goes in too where `files` has it.
    [[nodiscard]] std::string Install(const Entry& entry, const std::map<std::string, std::string>& files) const;

    /// Whether the folder lacks the entry's names dictionary as the list has it.
    [[nodiscard]] bool NeedsNames(const Entry& entry) const;
    /// Writes the entry's names dictionary, for a script installed without it.
    [[nodiscard]] std::string InstallNames(const Entry& entry, const std::string& bytes) const;

    struct Taken {
        std::vector<std::string> installed; ///< The IDs of the scripts
        std::vector<std::string> problems;  ///< What was not taken and why, for the user
    };
    /// Installs files the user chose, by name and bytes: "<ID>.lua" is a script, "<ID>.<name>" a
    /// data file. A script installed this way is the user's own.
    [[nodiscard]] Taken InstallFiles(const std::vector<std::pair<std::string, std::string>>& files) const;

    /// Removes the game's script and the data files that came with it from the list. False when
    /// there was no script.
    bool Remove(const std::string& id) const;

    /// For tests: asked before each step of Install's switch ("switch:<file>", "record"). True
    /// makes the step fail as a file that cannot be written would.
    static inline std::function<bool(std::string_view)> test_fault;

private:
    [[nodiscard]] std::string Write(const std::string& name, std::string_view bytes) const;
    [[nodiscard]] std::string Switch(const Entry& entry, const std::map<std::string, std::string>& files) const;
    void Undo() const;

    std::string path;
    std::string id_pattern;
};

} // namespace ScriptStore
