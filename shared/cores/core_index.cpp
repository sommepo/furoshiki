// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include <algorithm>
#include <charconv>
#include <limits>
#include <regex>
#include <nlohmann/json.hpp>
#include "../../cores/reader_core.h"
#include "core_index.h"
#include "core_info.h"

namespace Cores {

using Json = nlohmann::json;

const int CoreApiVersion = READER_CORE_API_VERSION;

namespace {

constexpr std::int64_t MaxSize = std::numeric_limits<std::int64_t>::max();

std::string TextOf(const Json& from, const char* key) {
    const auto found = from.is_object() ? from.find(key) : from.end();
    return found != from.end() && found->is_string() ? found->get<std::string>() : std::string();
}

std::int64_t NumberOf(const Json& from, const char* key) {
    const auto found = from.is_object() ? from.find(key) : from.end();
    return found != from.end() && found->is_number_integer() ? found->get<std::int64_t>() : 0;
}

int SmallNumberOf(const Json& from, const char* key) {
    const std::int64_t value = NumberOf(from, key);
    return value > std::numeric_limits<int>::max() || value < 0 ? 0 : static_cast<int>(value);
}

/// The items of a list or the members of an object; none for anything else.
const Json& Under(const Json& from, const char* key, bool object = false) {
    static const Json none = Json::array();
    const auto found = from.is_object() ? from.find(key) : from.end();
    return found != from.end() && (object ? found->is_object() : found->is_array()) ? *found : none;
}

std::string LowerHex(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(), [](char c) { return c >= 'A' && c <= 'F' ? static_cast<char>(c + 32) : c; });
    return text;
}

Release ReleaseOf(const Json& from) {
    Release release;
    release.revision = SmallNumberOf(from, "revision");
    release.api_version = SmallNumberOf(from, "api_version");
    release.min_program = TextOf(from, "min_program");
    release.upstream_version = TextOf(from, "upstream_version");
    release.source_commit = TextOf(from, "source_commit");
    release.notes = TextOf(from, "notes");
    for (const auto& [platform, given] : Under(from, "platforms", true).items()) {
        Asset asset{TextOf(given, "url"), NumberOf(given, "size"), NumberOf(given, "unpacked_size"), LowerHex(TextOf(given, "sha256"))};
        if (!asset.url.empty() && asset.sha256.size() == 64) {
            release.platforms.emplace(platform, std::move(asset));
        }
    }
    return release;
}

// ---- Versions ----

std::string_view Trimmed(std::string_view text) {
    constexpr std::string_view space = " \t\r\n";
    const std::size_t first = text.find_first_not_of(space);
    return first == text.npos ? std::string_view() : text.substr(first, text.find_last_not_of(space) - first + 1);
}

/// All of `text` as a number, or nothing.
std::optional<int> Number(std::string_view text) {
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    return error == std::errc() && end == text.data() + text.size() ? std::optional(value) : std::nullopt;
}

std::vector<std::string_view> Parts(std::string_view text) {
    std::vector<std::string_view> parts;
    for (std::size_t dot; (dot = text.find('.')) != text.npos; text.remove_prefix(dot + 1)) {
        parts.push_back(text.substr(0, dot));
    }
    parts.push_back(text);
    return parts;
}

struct Version {
    std::vector<int> numbers;
    std::vector<std::string_view> pre; ///< "beta1", or "rc" and "2" of "rc.2"
};

/// A release version ("0.7.12", "v0.7.0-beta1"; "+build" is passed over), or nothing.
std::optional<Version> ParseVersion(std::string_view text) {
    text = Trimmed(text);
    if (text.starts_with('v') || text.starts_with('V')) {
        text.remove_prefix(1);
    }
    text = text.substr(0, text.find('+'));
    const std::size_t dash = text.find('-');
    Version version;
    for (const std::string_view part : Parts(text.substr(0, dash))) {
        const std::optional<int> number = Number(part);
        if (!number) {
            return std::nullopt;
        }
        version.numbers.push_back(*number);
    }
    if (dash != text.npos) {
        version.pre = Parts(text.substr(dash + 1));
        if (std::any_of(version.pre.begin(), version.pre.end(), [](std::string_view part) { return part.empty(); })) {
            return std::nullopt;
        }
    }
    return version;
}

int Compare(int a, int b) {
    return a < b ? -1 : a > b;
}

/// "beta2" is before "beta10", a number is before a word.
int ComparePre(std::string_view a, std::string_view b) {
    const std::optional<int> a_number = Number(a), b_number = Number(b);
    if (a_number && b_number) {
        return Compare(*a_number, *b_number);
    }
    if (a_number || b_number) {
        return a_number ? -1 : 1;
    }
    const std::size_t a_word = a.find_last_not_of("0123456789") + 1, b_word = b.find_last_not_of("0123456789") + 1;
    if (a.substr(0, a_word) == b.substr(0, b_word)) {
        const std::optional<int> a_tail = Number(a.substr(a_word)), b_tail = Number(b.substr(b_word));
        if (a_tail && b_tail) {
            return Compare(*a_tail, *b_tail);
        }
    }
    return Compare(a.compare(b), 0);
}

} // namespace

std::optional<std::vector<IndexCore>> ParseIndex(std::string_view text, std::string& error) {
    const Json root = Json::parse(text.begin(), text.end(), nullptr, false);
    const std::int64_t format = NumberOf(root, "format");
    if (format != IndexFormat) {
        error = format > IndexFormat ? "Update Furoshiki to see newer cores." : "Couldn't read the list of cores. Try again later.";
        return std::nullopt;
    }
    std::vector<IndexCore> cores;
    for (const Json& given : Under(root, "cores")) {
        IndexCore core{TextOf(given, "id"),         TextOf(given, "console"), TextOf(given, "kind"),       TextOf(given, "name"),
                       TextOf(given, "system"),     TextOf(given, "short_name"), TextOf(given, "licence"), TextOf(given, "source_url"),
                       TextOf(given, "runs_on"),    TextOf(given, "saves_note"), {}};
        if (!UsableId(core.id) || core.console.empty()) {
            continue;
        }
        for (const Json& release : Under(given, "releases")) {
            if (Release read = ReleaseOf(release); read.revision > 0) {
                core.releases.push_back(std::move(read));
            }
        }
        std::stable_sort(core.releases.begin(), core.releases.end(), [](const Release& a, const Release& b) { return a.revision > b.revision; });
        cores.push_back(std::move(core));
    }
    return cores;
}

std::vector<IndexCore> MergeIndexes(std::vector<IndexCore> base, std::vector<IndexCore> extra) {
    std::erase_if(base, [&extra](const IndexCore& core) {
        return std::any_of(extra.begin(), extra.end(), [&core](const IndexCore& other) { return other.id == core.id; });
    });
    std::move(extra.begin(), extra.end(), std::back_inserter(base));
    return base;
}

bool ProgramAtLeast(std::string_view have, std::string_view need) {
    if (Trimmed(need).empty()) {
        return true;
    }
    std::optional<Version> wanted = ParseVersion(need), got = ParseVersion(have);
    if (!wanted || !got) {
        return wanted.has_value(); // a program that is no release ("dev") is the newest there is
    }
    const std::size_t length = std::max(wanted->numbers.size(), got->numbers.size());
    wanted->numbers.resize(length);
    got->numbers.resize(length);
    if (got->numbers != wanted->numbers) {
        return got->numbers > wanted->numbers;
    }
    if (got->pre.empty() || wanted->pre.empty()) {
        return got->pre.empty(); // a release is after its previews
    }
    for (std::size_t i = 0; i < std::min(got->pre.size(), wanted->pre.size()); ++i) {
        if (const int order = ComparePre(got->pre[i], wanted->pre[i]); order != 0) {
            return order > 0;
        }
    }
    return got->pre.size() >= wanted->pre.size();
}

bool NewerVersion(std::string_view there, std::string_view here) {
    return ParseVersion(there).has_value() && !ProgramAtLeast(here, there);
}

bool SupportsCore(std::string_view program, std::string_view minimum) {
    static const std::regex preview(R"([vV]?0\.7\.0-(?:beta|rc)(?:\.?[0-9]+)?(?:\+[^ ]+)?)");
    return ProgramAtLeast(program, minimum) ||
           (minimum == "0.7.0" && std::regex_match(program.begin(), program.end(), preview));
}

Pick PickRelease(const IndexCore& core, const std::string& platform, std::string_view program) {
    std::string needs;
    for (const Release& release : core.releases) {
        const auto asset = release.platforms.find(platform);
        if (release.api_version != CoreApiVersion || asset == release.platforms.end()) {
            continue;
        }
        if (SupportsCore(program, release.min_program)) {
            return {&release, &asset->second, {}};
        }
        if (needs.empty()) {
            needs = release.min_program;
        }
    }
    return {nullptr, nullptr, needs};
}

std::int64_t SpaceNeeded(std::int64_t size, std::int64_t unpacked) {
    return BatchSpaceNeeded({{size, unpacked}});
}

std::int64_t BatchSpaceNeeded(const std::vector<Download>& downloads) {
    if (downloads.empty()) {
        return 0;
    }
    const auto sum = [](std::int64_t a, std::int64_t b) { return a > MaxSize - b ? MaxSize : a + b; };
    std::int64_t largest = 0, unpacked = 0;
    for (const Download& download : downloads) {
        const std::int64_t size = std::max<std::int64_t>(download.size, 0);
        const std::int64_t guess = size > MaxSize / 3 ? MaxSize : size * 3 / 2;
        largest = std::max(largest, size);
        unpacked = sum(unpacked, std::max(download.unpacked, guess));
    }
    return sum(sum(largest, unpacked), 16 << 20);
}

std::int64_t UnpackedLimit(std::int64_t unpacked) {
    constexpr std::int64_t mib = 1 << 20;
    return unpacked <= 0 ? 512 * mib : std::clamp(std::min(unpacked, 1024 * mib) * 2, 64 * mib, 2048 * mib);
}

} // namespace Cores
