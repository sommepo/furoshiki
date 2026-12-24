// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The folder of the cores a user installed: checking a new one, putting it in place, going back
// to the revision before, removing, and finishing what an earlier run left half done. The app
// downloads and unpacks, and holds the folder's lock while it calls what changes something.
//
//   <id>/         an installed core (core.json, its library, COPYING.txt, SOURCE.txt, licenses/)
//   <id>.prev/    the revision before, for Roll back
//   <id>.new/     an unpacked core, not yet checked and in place
//   <id>.staged/  an update that waits for the next start, as the core is loaded
//   <id>.drop/    the revision a roll back is taking away (<id>.dropped in old Android versions)
//   <id>.remove, <id>.rollback   a removal or a roll back to finish at the next start
//   <id>.disabled the user removed it: a copy that came with the app is not used either
//   <id>.loading  the core is being started; still there at the next start, it crashed
//   .tmp/         downloads
//
// Functions that give text give what went wrong, for the user, or nothing. The rules are the
// examples in shared/testdata/core_folders.json.

#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "core_info.h"

namespace Cores {

/// Reads `folder`'s core.json and checks that the folder is a core that `program` can load, with
/// its library, and the core `want_id` where that is given.
[[nodiscard]] std::string CheckCore(const std::string& folder, std::string_view want_id, std::string_view program,
                                    PackedCore& core);

/// Marks the core in `folder` as installed from a file.
void MarkLocal(const std::string& folder);

/// The user's cores folder. `loaded` in the calls below: the program has the core loaded, so that
/// the change waits for the next start (ApplyPending).
class CoresFolder {
public:
    explicit CoresFolder(const std::string& path);

    /// The whole cores in it, by id.
    [[nodiscard]] std::map<std::string, PackedCore> Installed() const;

    /// Puts `<id>.new` in place, the one before kept as `<id>.prev`.
    [[nodiscard]] std::string Place(const std::string& id, bool loaded = false) const;
    /// Removes the core and its revision before.
    [[nodiscard]] std::string Remove(const std::string& id, bool loaded = false) const;
    /// Puts `<id>.prev` back in place of the core.
    [[nodiscard]] std::string RollBack(const std::string& id, bool loaded = false) const;

    /// What waits for the next start: "update", "remove", "rollback" or empty.
    [[nodiscard]] std::string Pending(const std::string& id) const;
    /// The revision that RollBack puts back, 0 when it does not say; nothing when there is none.
    [[nodiscard]] std::optional<int> Previous(const std::string& id) const;

    /// Finishes what waits for this start, puts the revision before back where a change stopped
    /// between its renames, and clears what an install left. Called before any core is looked for.
    /// Gives a line a change, for the log.
    std::vector<std::string> ApplyPending() const;

    /// The mark around a core's start.
    void MarkLoading(const std::string& id, bool on) const;
    [[nodiscard]] bool CrashedLoading(const std::string& id) const;

private:
    [[nodiscard]] std::filesystem::path At(std::string_view id, std::string_view end = {}) const;
    [[nodiscard]] std::vector<std::string> IdsWith(std::string_view end) const;

    std::filesystem::path path;
};

// ---- A core's zip ----

/// An entry of a zip: its name, and its size unpacked as the zip says it.
struct ZipEntry {
    std::string name;
    std::int64_t size{};
};

/// Where each entry goes. A zip with everything inside one folder is unpacked without that folder.
struct ZipPlan {
    std::string error;              ///< Why the zip is refused, or nothing
    std::vector<std::string> paths; ///< For each entry, its path in the core's folder; empty: none
};

/// Refuses an entry whose path leaves the folder, and entries of more than `limit` bytes together.
/// The app still counts what it writes, as a zip can say too little.
[[nodiscard]] ZipPlan PlanUnpack(const std::vector<ZipEntry>& entries, std::int64_t limit);

/// Which of a zip's entries is the core's core.json: at the top, or in the one folder there; -1: none.
[[nodiscard]] int CoreJsonEntry(const std::vector<std::string>& names);

/// What to say of a zip without one.
inline constexpr const char* NoCoreJson = "it isn't a Furoshiki core (it has no core.json)";

/// Reads the core.json found in a zip.
[[nodiscard]] std::string CheckCoreJson(std::string_view text, PackedCore& core);

} // namespace Cores
