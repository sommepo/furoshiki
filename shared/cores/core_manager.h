// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The core manager: what both apps need to know about the cores installed, without Qt and
// without loading a core (docs/layout.md, "Cores"; home/docs/cores.md).
//
// - Finding the installed cores in the cores folders, a folder per core or a file per core.
// - Reading each core's core.json.
// - Choosing which core plays a game when a console has several cores.
// - The identified-games cache (identified.json): what each core said of each file.
// - The script interface version: a core says which one it offers, a script which one it was
//   written for, and a script for another version is refused with a message.
//
// The desktop program (home/src) calls it today. The Android app is to call it through its
// native library (docs/layout.md, "The core manager on Android").

#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Cores {

/// core.json's format this code reads; a file of a newer format is skipped.
inline constexpr int CoreJsonFormat = 1;

/// The script interface this program offers by default: the version a core.json without
/// "script_api" offers, and the one a script without "-- reader: script_api N" is written for.
inline constexpr int DefaultScriptApi = 1;

/// A core's file found in one of the cores folders.
struct InstalledCore {
    std::string id;     ///< "pcsx2", from reader_core_pcsx2.dll
    std::string binary; ///< The core's file
    bool user_data{};   ///< In the program's user-data folder (downloaded or installed from a file)
};

/// The id in a core's file name: "pcsx2" for reader_core_pcsx2.dll, libreader_core_pcsx2.so or
/// reader_core_pcsx2.so; empty for a file that is no core.
[[nodiscard]] std::string CoreIdOfFile(const std::string& file_name);

/// The folders cores are looked for in, first first: `given` (READER_HOME_CORES, for tests),
/// the user-data folder `<program>/cores`, then `<app>/cores` and `<app>` beside the program.
[[nodiscard]] std::vector<std::string> CoreFolders(const std::string& given, const std::string& program,
                                                   const std::string& app);

/// Every core in `folders`: a folder of its own (`<id>/reader_core_<id>.so`, `.dll`, or on
/// Android `lib` before it) or a file straight in the folder. The first core of an id found wins.
/// Folders whose names begin with a dot (a download not finished) are passed by. A core found in
/// `user_data` is marked as the user's.
[[nodiscard]] std::vector<InstalledCore> FindInstalledCores(const std::vector<std::string>& folders,
                                                            const std::string& user_data);

/// One setting a core lists in its core.json.
struct CoreSetting {
    std::string key, label, default_value;
    int kind{};
    double low{}, high{}, step{};
    std::vector<std::string> choices, choice_labels;
    uint32_t flags{};
};

/// What a core's core.json says.
struct CoreManifest {
    std::string id, key, name, version, system, short_name, app, app_name, game_id, script_index_url;
    int api_version{};
    int script_api{DefaultScriptApi}; ///< The script interface version the core offers
    uint32_t features{};
    bool identifies{}; ///< It can tell a game's ID from its file (reader_core_api.identify)
    uint32_t ports{1};
    uint32_t pointer_screens{};
    int32_t state_slots{};
    std::vector<std::string> types; ///< The files its games are, lower case without the dot
    std::vector<CoreSetting> settings;

    /// Whether `app` names this core's console: its app key, or the program's own file of the
    /// console ("reader-home-<key>").
    [[nodiscard]] bool Plays(std::string_view app) const;
    [[nodiscard]] bool TakesType(std::string_view suffix) const;
};

/// Reads core.json's text. False, with `error`, when it is not one or is of a newer format.
[[nodiscard]] bool ParseCoreJson(std::string_view text, CoreManifest& manifest, std::string& error);

// ---- The script interface version ----

/// The version a script says it was written for: the number in its header line
/// "-- reader: script_api N" (among the comment lines at its top), else DefaultScriptApi.
[[nodiscard]] int ScriptApiOf(std::string_view script);

/// Empty when a script for `script_api` can run on `core`; else what to tell the user.
[[nodiscard]] std::string ScriptApiProblem(int script_api, const CoreManifest& core);

/// The same for a script's text.
[[nodiscard]] std::string CheckScript(std::string_view script, const CoreManifest& core);

// ---- The identified-games cache ----

/// What one core said of one file.
struct Identified {
    std::string stamp; ///< The file's size and time when it was asked ("size:ms")
    std::string id, title; ///< An empty id: no game of this core's
};

/// identified.json: for each core, the stamp of the core's own file and what it said of each
/// file, by the file's canonical path. A core whose file changed is asked again.
class IdentifiedCache {
public:
    [[nodiscard]] bool Load(const std::string& path);
    [[nodiscard]] bool Save(const std::string& path) const;
    [[nodiscard]] bool LoadText(std::string_view text);
    [[nodiscard]] std::string Text() const;

    /// The files a core said something of, while its file's stamp is `core_stamp`; an empty
    /// `core_stamp` takes them whatever the stamp.
    [[nodiscard]] std::map<std::string, Identified> FilesOf(const std::string& core, const std::string& core_stamp) const;
    /// What `core` said of `canonical`. With a `stamp`, only while the file is the same.
    [[nodiscard]] std::optional<Identified> Find(const std::string& core, const std::string& canonical,
                                                 const std::string& stamp = {}) const;
    /// Replaces what is kept of `core`.
    void Set(const std::string& core, const std::string& core_stamp, std::map<std::string, Identified> files);

private:
    struct Kept {
        std::string core_stamp;
        std::map<std::string, Identified> files;
    };
    std::map<std::string, Kept> cores;
};

/// A file's size and time as the cache keeps them: "size:milliseconds since 1970".
[[nodiscard]] std::string FileStamp(const std::string& path);

// ---- Choosing a game's core ----

/// The game file a core is chosen for.
struct GameFile {
    std::string path;      ///< As the library has it
    std::string canonical; ///< Links resolved; the cache's key
    std::string stamp;     ///< FileStamp(path)
};

/// How a core is chosen.
struct ChoiceRules {
    /// Read the file's own header (shared/identify) to find its console. Off where a choice is
    /// made on every paint and must not open the file.
    bool read_file{true};
    /// Take the cache's answer only while the file's stamp is the one kept.
    bool check_stamp{true};
};

/// Loads candidate `core` (an index into the cores given to ChooseCore) and asks it whether the
/// file is a game of its. Not given where no core may be loaded.
using AskCore = std::function<bool(std::size_t core)>;

/// The core that plays a game, as an index into `cores`; nullopt when no core plays it.
///
/// The candidates are the cores of the console `app` names, or, with no `app` (a file opened by
/// itself), the cores that take the file's type. With one, it plays the game. With several:
///   1. the core stored with the game's library entry (`stored`), while it is a candidate;
///   2. the console the file's header names (shared/identify), with no core loaded;
///   3. the core the cache says took the file when the games were looked for;
///   4. each candidate that can identify, loaded and asked in turn (`ask`);
///   5. the first candidate.
[[nodiscard]] std::optional<std::size_t> ChooseCore(const std::vector<const CoreManifest*>& cores, std::string_view app,
                                                    const GameFile& file, std::string_view stored,
                                                    const IdentifiedCache& cache, const AskCore& ask = {},
                                                    ChoiceRules rules = {});

/// The candidates ChooseCore takes, in order, as indexes into `cores`.
[[nodiscard]] std::vector<std::size_t> Candidates(const std::vector<const CoreManifest*>& cores, std::string_view app,
                                                  const std::string& path);

// ---- Game folders found without being added ----

/// Where this computer keeps folders that may hold games (ThisComputer).
struct GamePlaces {
    std::filesystem::path home;               ///< The user's home folder
    std::vector<std::filesystem::path> drives; ///< Drive roots (Windows: C:\, D:\ ...)
    std::vector<std::filesystem::path> media;  ///< Folders whose subfolders are cards and drives (/run/media/<user>)
    std::vector<std::filesystem::path> fixed;  ///< Folders looked in as they are (/userdata/roms on Batocera)
};

/// This computer's places: the home folder, and fixed and removable drives (Windows) or the
/// folders cards and drives are mounted in (elsewhere).
[[nodiscard]] GamePlaces ThisComputer();

/// Every folder looked in for games without the user adding it: "Games" in the home folder and
/// at the root of every drive and card, and other front ends' game folders (EmuDeck's
/// Emulation/roms, ES-DE's ROMs, RetroDECK's retrodeck/roms, Batocera's /userdata/roms).
[[nodiscard]] std::vector<std::filesystem::path> GameFolderCandidates(const GamePlaces& places);

/// The candidates that are folders here, each once (by its canonical path), in order.
[[nodiscard]] std::vector<std::filesystem::path> FoundGameFolders(const GamePlaces& places);

} // namespace Cores
