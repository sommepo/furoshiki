// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <system_error>
#include <nlohmann/json.hpp>
#include "../files/files.h"
#include "core_folder.h"
#include "core_index.h"

namespace Cores {

namespace fs = std::filesystem;

namespace {

constexpr const char* BadId = "not a usable core id";
constexpr const char* CannotWrite = "couldn't write in the cores folder";
constexpr const char* TooLarge = "the zip file unpacks to more than it should";

bool IsFolder(const fs::path& path) {
    std::error_code error;
    return fs::is_directory(path, error);
}

bool IsFile(const fs::path& path) {
    std::error_code error;
    return fs::is_regular_file(path, error);
}

/// True when nothing is there afterwards.
bool RemoveAll(const fs::path& path) {
    std::error_code error;
#ifdef _WIN32
    // Windows does not delete a read-only file.
    for (fs::recursive_directory_iterator it(path, error), end; !error && it != end; it.increment(error)) {
        std::error_code ignored;
        fs::permissions(it->path(), fs::perms::owner_write, fs::perm_options::add, ignored);
    }
#endif
    fs::remove_all(path, error);
    return !error;
}

bool Move(const fs::path& from, const fs::path& to) {
    std::error_code error;
    fs::rename(from, to, error);
    return !error;
}

bool Mark(const fs::path& path) {
    return Files::WriteWhole(path, {});
}

/// The core in `folder`, or nothing where it is not the core `id` whole.
std::optional<PackedCore> WholeCore(const fs::path& folder, std::string_view id) {
    PackedCore core;
    std::string why;
    const std::optional<std::string> text = Files::Read(folder / "core.json");
    if (!text || !ParsePackedCore(*text, core, why) || core.manifest.id != id || !IsFile(folder / CoreFileName(id))) {
        return std::nullopt;
    }
    return core;
}

} // namespace

std::string CheckCoreJson(std::string_view text, PackedCore& core) {
    std::string why;
    if (!ParsePackedCore(text, core, why)) {
        return "it isn't a Furoshiki core (" + why + ")";
    }
    if (!UsableId(core.manifest.id)) {
        return "its core.json has no usable id";
    }
    return UsableId(core.manifest.key) ? std::string() : "its core.json has no usable console key";
}

std::string CheckCore(const std::string& folder, std::string_view want_id, std::string_view program, PackedCore& core) {
    const fs::path at = Files::PathOf(folder);
    const std::optional<std::string> text = Files::Read(at / "core.json");
    if (!text) {
        return NoCoreJson;
    }
    if (const std::string error = CheckCoreJson(*text, core); !error.empty()) {
        return error;
    }
    const std::string& id = core.manifest.id;
    if (!want_id.empty() && id != want_id) {
        return "it is the " + id + " core, not " + std::string(want_id);
    }
    if (core.manifest.api_version != CoreApiVersion) {
        return core.manifest.api_version > CoreApiVersion ? "This core needs a newer version of Furoshiki."
                                                          : "This core needs an older version of Furoshiki.";
    }
    if (!IsFile(at / CoreFileName(id))) {
        return "it has no " + CoreFileName(id) + ". It may be for another device";
    }
    if (!SupportsCore(program, core.min_program)) {
        return "it needs Furoshiki " + core.min_program + " or newer. Update Furoshiki first";
    }
    return {};
}

void MarkLocal(const std::string& folder) {
    const fs::path file = Files::PathOf(folder) / "core.json";
    if (const std::optional<std::string> text = Files::Read(file)) {
        nlohmann::json root = nlohmann::json::parse(*text, nullptr, false);
        if (root.is_object()) {
            root["source"] = "local";
            (void)Files::WriteWhole(file, root.dump(1, ' ', false, nlohmann::json::error_handler_t::replace));
        }
    }
}

CoresFolder::CoresFolder(const std::string& path) : path(Files::PathOf(path)) {}

fs::path CoresFolder::At(std::string_view id, std::string_view end) const {
    return path / Files::PathOf(std::string(id).append(end));
}

/// The usable ids that have a file or a folder `<id><end>`, in order.
std::vector<std::string> CoresFolder::IdsWith(std::string_view end) const {
    std::vector<std::string> ids;
    std::error_code error;
    for (fs::directory_iterator it(path, error), last; !error && it != last; it.increment(error)) {
        const std::u8string name = it->path().filename().u8string();
        const std::string_view text(reinterpret_cast<const char*>(name.data()), name.size());
        if (text.ends_with(end) && UsableId(text.substr(0, text.size() - end.size()))) {
            ids.emplace_back(text.substr(0, text.size() - end.size()));
        }
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}

std::map<std::string, PackedCore> CoresFolder::Installed() const {
    std::map<std::string, PackedCore> cores;
    for (const std::string& id : IdsWith({})) {
        if (std::optional<PackedCore> core = WholeCore(At(id), id); core && UsableId(core->manifest.key)) {
            cores.emplace(id, std::move(*core));
        }
    }
    return cores;
}

std::string CoresFolder::Place(const std::string& id, bool loaded) const {
    if (!UsableId(id)) {
        return BadId;
    }
    const fs::path fresh = At(id, ".new"), now = At(id), before = At(id, ".prev");
    if (loaded) {
        if (!RemoveAll(At(id, ".staged")) || !Move(fresh, At(id, ".staged"))) {
            return "couldn't move the new core into place";
        }
        RemoveAll(At(id, ".remove"));
        RemoveAll(At(id, ".rollback"));
        return {};
    }
    if (IsFolder(now)) {
        RemoveAll(before);
        if (!Move(now, before)) {
            return "couldn't move the installed core aside. Close anything using it and try again";
        }
    }
    if (!Move(fresh, now)) {
        // The one before goes back, so the core is as it was.
        if (IsFolder(before) && !Files::Exists(now)) {
            (void)Move(before, now);
        }
        return "couldn't move the new core into place";
    }
    MarkLoading(id, false);
    return {};
}

std::string CoresFolder::Remove(const std::string& id, bool loaded) const {
    if (!UsableId(id)) {
        return BadId;
    }
    const fs::path marker = At(id, ".remove");
    if (loaded) {
        RemoveAll(At(id, ".rollback"));
        RemoveAll(At(id, ".staged"));
        return Mark(marker) ? std::string() : CannotWrite;
    }
    // The marker is written first: a removal that stops half way is finished at the next start,
    // and the revision before is never taken for one to put back.
    const bool asked_before = Files::Exists(marker);
    if (!asked_before && !Mark(marker)) {
        return CannotWrite;
    }
    // The active copy goes last: while a backup is there, a missing one looks like a failed update.
    if (!RemoveAll(At(id, ".staged")) || !RemoveAll(At(id, ".new")) || !RemoveAll(At(id, ".prev")) || !RemoveAll(At(id))) {
        // Still installed. A removal asked for now is given up; one that waited for this start
        // keeps its marker.
        if (!asked_before) {
            RemoveAll(marker);
        }
        return "couldn't remove it. Close anything using it and try again";
    }
    MarkLoading(id, false);
    return Move(marker, At(id, ".disabled")) ? std::string() : CannotWrite;
}

std::string CoresFolder::RollBack(const std::string& id, bool loaded) const {
    if (!UsableId(id)) {
        return BadId;
    }
    const fs::path before = At(id, ".prev"), now = At(id), dropped = At(id, ".drop");
    if (!IsFolder(before)) {
        return "there is no earlier version to go back to";
    }
    if (loaded) {
        RemoveAll(At(id, ".remove"));
        RemoveAll(At(id, ".staged"));
        return Mark(At(id, ".rollback")) ? std::string() : CannotWrite;
    }
    RemoveAll(dropped);
    if (IsFolder(now) && !Move(now, dropped)) {
        return "couldn't move the installed core aside. Close anything using it and try again";
    }
    if (!Move(before, now)) {
        (void)Move(dropped, now);
        return "couldn't put the earlier version back";
    }
    RemoveAll(dropped);
    MarkLoading(id, false);
    return {};
}

std::string CoresFolder::Pending(const std::string& id) const {
    if (!UsableId(id)) {
        return {};
    }
    return Files::Exists(At(id, ".remove"))     ? "remove"
           : Files::Exists(At(id, ".rollback")) ? "rollback"
           : IsFolder(At(id, ".staged"))        ? "update"
                                                : "";
}

std::optional<int> CoresFolder::Previous(const std::string& id) const {
    if (!UsableId(id) || !IsFolder(At(id, ".prev"))) {
        return std::nullopt;
    }
    PackedCore core;
    std::string why;
    const std::optional<std::string> text = Files::Read(At(id, ".prev") / "core.json");
    return text && ParsePackedCore(*text, core, why) ? core.revision : 0;
}

std::vector<std::string> CoresFolder::ApplyPending() const {
    std::vector<std::string> done;
    const auto say = [&done](const char* did, const char* failed, const std::string& id, const std::string& error) {
        done.push_back(error.empty() ? std::string(did) + " the " + id + " core"
                                     : std::string("couldn't ") + failed + " the " + id + " core: " + error);
    };
    for (const std::string& id : IdsWith(".remove")) {
        say("removed", "remove", id, Remove(id));
    }
    for (const std::string& id : IdsWith(".rollback")) {
        const std::string error = RollBack(id);
        if (error.empty() || !IsFolder(At(id, ".prev"))) {
            RemoveAll(At(id, ".rollback"));
        }
        say("rolled back", "roll back", id, error);
    }
    // An update or a roll back that stopped between its two renames left no `<id>`, only the
    // revision before: it goes back before anything is cleared.
    for (const std::string& id : IdsWith(".prev")) {
        if (Files::Exists(At(id)) || Files::Exists(At(id, ".remove")) || !WholeCore(At(id, ".prev"), id)) {
            continue;
        }
        // Older versions could leave a backup behind a removal: with nothing of a change that
        // stopped, it stays removed.
        if (Files::Exists(At(id, ".disabled")) && !Files::Exists(At(id, ".new")) && !Files::Exists(At(id, ".drop")) &&
            !Files::Exists(At(id, ".dropped"))) {
            continue;
        }
        done.push_back(Move(At(id, ".prev"), At(id)) ? "restored previous " + id + " core after an incomplete update"
                                                     : "couldn't restore previous " + id + " core");
    }
    for (const char* end : {".new", ".drop", ".dropped"}) {
        for (const std::string& id : IdsWith(end)) {
            RemoveAll(At(id, end));
        }
    }
    for (const std::string& id : IdsWith(".staged")) {
        if (Files::Exists(At(id, ".remove"))) {
            continue;
        }
        std::string error = "couldn't move the staged core";
        if (Move(At(id, ".staged"), At(id, ".new"))) {
            error = Place(id);
            if (!error.empty()) {
                (void)Move(At(id, ".new"), At(id, ".staged")); // for the next start
            }
        }
        say("updated", "update", id, error);
    }
    RemoveAll(path / ".tmp");
    return done;
}

void CoresFolder::MarkLoading(const std::string& id, bool on) const {
    if (!UsableId(id)) {
        return;
    }
    if (on) {
        std::error_code error;
        fs::create_directories(path, error);
        (void)Mark(At(id, ".loading"));
    } else {
        RemoveAll(At(id, ".loading"));
    }
}

bool CoresFolder::CrashedLoading(const std::string& id) const {
    return UsableId(id) && Files::Exists(At(id, ".loading"));
}

// ---- A core's zip ----

ZipPlan PlanUnpack(const std::vector<ZipEntry>& entries, std::int64_t limit) {
    if (limit <= 0) {
        return {TooLarge, {}};
    }
    if (entries.empty()) {
        return {"the zip file is empty", {}};
    }
    const std::string top = entries.front().name.substr(0, entries.front().name.find('/') + 1);
    bool one_folder = !top.empty();
    std::int64_t total = 0;
    for (const ZipEntry& entry : entries) {
        const std::string& name = entry.name;
        if (name.empty() || name.front() == '/' || name.find('\\') != name.npos || name.find('\0') != name.npos ||
            (name.size() > 1 && name[1] == ':') || ('/' + name + '/').find("/../") != std::string::npos) {
            return {"the zip file has a path outside its folder (" + name + ")", {}};
        }
        if (entry.size > limit - total) {
            return {TooLarge, {}};
        }
        total += std::max<std::int64_t>(entry.size, 0);
        one_folder = one_folder && name.starts_with(top);
    }
    ZipPlan plan;
    for (const ZipEntry& entry : entries) {
        plan.paths.push_back(one_folder ? entry.name.substr(top.size()) : entry.name);
    }
    return plan;
}

int CoreJsonEntry(const std::vector<std::string>& names) {
    int best = -1;
    for (std::size_t i = 0; i < names.size(); ++i) {
        const std::string& name = names[i];
        if ((name == "core.json" || (std::count(name.begin(), name.end(), '/') == 1 && name.ends_with("/core.json"))) &&
            (best < 0 || name.size() < names[static_cast<std::size_t>(best)].size())) {
            best = static_cast<int>(i);
        }
    }
    return best;
}

} // namespace Cores
