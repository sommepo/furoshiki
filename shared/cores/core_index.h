// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// The list of cores to download (index.json, made by home/tools/cores-index.py): reading it, and
// choosing the release of a core that this program and this device can use. Its signature is
// checked with ed25519.h. The app fetches the list.

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Cores {

/// What index.json's format is; a newer one is refused.
inline constexpr int IndexFormat = 1;

/// The interface version of the cores this program loads (READER_CORE_API_VERSION).
extern const int CoreApiVersion;

/// One platform's download of a core's release.
struct Asset {
    std::string url;
    std::int64_t size{};          ///< The zip's bytes
    std::int64_t unpacked_size{}; ///< What it unpacks to; 0 when not said
    std::string sha256;           ///< The zip's, lower-case hex
};

/// One revision of a core.
struct Release {
    int revision{};
    int api_version{};
    std::string min_program;      ///< The oldest Furoshiki that runs it, "0.7.0"
    std::string upstream_version; ///< The emulator's own version, "2.3"
    std::string source_commit, notes;
    std::map<std::string, Asset> platforms; ///< By platform: "windows-x64", "linux-x64", "android-arm64"
};

/// One core of the list.
struct IndexCore {
    std::string id, console, kind, name, system, short_name, licence, source_url, runs_on, saves_note;
    std::vector<Release> releases; ///< Newest first
};

/// Reads index.json. Nothing, and `error` for the user, when it is not one or is of a newer format.
[[nodiscard]] std::optional<std::vector<IndexCore>> ParseIndex(std::string_view text, std::string& error);

/// `base`'s cores with `extra`'s: a core both name is `extra`'s.
[[nodiscard]] std::vector<IndexCore> MergeIndexes(std::vector<IndexCore> base, std::vector<IndexCore> extra);

/// Whether program version `have` is `need` or newer ("0.7.12" against "0.7.0"). A build that is
/// no release ("dev") is newer than every version.
[[nodiscard]] bool ProgramAtLeast(std::string_view have, std::string_view need);

/// Whether the release `there` is newer than version `here`. Never when `there` is no version or
/// `here` is a build that is no release.
[[nodiscard]] bool NewerVersion(std::string_view there, std::string_view here);

/// Whether `program` can run a core that asks for `minimum`: ProgramAtLeast, and the 0.7.0 betas
/// and release candidates run the cores made for 0.7.0.
[[nodiscard]] bool SupportsCore(std::string_view program, std::string_view minimum);

/// The release of `core` to install here: the newest of this program's interface version with a
/// download for `platform` that `program` runs. When there is none, `needs_program` says which
/// Furoshiki the newest one for this platform needs. The pointers are into `core`.
struct Pick {
    const Release* release{};
    const Asset* asset{};
    std::string needs_program;
};
[[nodiscard]] Pick PickRelease(const IndexCore& core, const std::string& platform, std::string_view program);

/// The free bytes to have before a zip of `size` bytes that unpacks to `unpacked` (0: not known)
/// is downloaded and unpacked.
[[nodiscard]] std::int64_t SpaceNeeded(std::int64_t size, std::int64_t unpacked);

/// A download of a batch: the zip's bytes, and what it unpacks to (0: not known).
struct Download {
    std::int64_t size{}, unpacked{};
};

/// The free bytes to have before several cores are installed one after another: all of them
/// unpacked, and the largest zip, since each zip is deleted before the next is downloaded.
/// Nothing for no download, and SpaceNeeded for one.
[[nodiscard]] std::int64_t BatchSpaceNeeded(const std::vector<Download>& downloads);

/// The most bytes a zip may unpack to when the list says `unpacked` (0: not said).
[[nodiscard]] std::int64_t UnpackedLimit(std::int64_t unpacked);

} // namespace Cores
