// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "dict/library.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <queue>
#include <random>
#include <set>
#include <sstream>
#include <unordered_map>
#include <unordered_set>
#include <zstd.h>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#include "dict/format.h"
#include "dict/importer.h"
#include "dict/json.h"
#include "dict/mapped_file.h"

namespace Dict {

namespace fs = std::filesystem;
using namespace Format;

std::string ScopeText(const std::vector<std::string>& games) {
    std::vector<std::string> ids;
    for (std::string game : games) {
        while (!game.empty() && (game.back() == ' ' || game.back() == '\t')) {
            game.pop_back();
        }
        while (!game.empty() && (game.front() == ' ' || game.front() == '\t')) {
            game.erase(game.begin());
        }
        std::transform(game.begin(), game.end(), game.begin(),
                       [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (!game.empty() && game.find('|') == std::string::npos &&
            std::find(ids.begin(), ids.end(), game) == ids.end()) {
            ids.push_back(game);
        }
    }
    if (ids.empty()) {
        return {};
    }
    std::string out = "|";
    for (const std::string& id : ids) {
        out += id;
        out += '|';
    }
    return out;
}

namespace {

fs::path PathOf(const std::string& utf8) {
    return fs::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string ReadFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

struct Part {
    const void* data;
    std::size_t size;
};

/// Writes `parts` one after the other to a new file beside `path` and puts it in its place, so
/// that `path` is never half written.
bool WriteParts(const fs::path& path, std::initializer_list<Part> parts) {
    fs::path temporary = path;
    temporary += ".new";
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        for (const Part& part : parts) {
            // A stream counts in a signed size: a large part goes through in pieces.
            constexpr std::size_t Piece = std::size_t{1} << 30;
            const char* at = static_cast<const char*>(part.data);
            for (std::size_t left = part.size; left > 0 && out;) {
                const std::size_t now = std::min(left, Piece);
                out.write(at, static_cast<std::streamsize>(now));
                at += now;
                left -= now;
            }
        }
        out.close();
        if (!out) {
            std::error_code ignored;
            fs::remove(temporary, ignored);
            return false;
        }
    }
    std::error_code error;
    fs::rename(temporary, path, error);
    if (error) {
        std::error_code ignored;
        fs::remove(temporary, ignored);
        return false;
    }
    return true;
}

bool WriteWhole(const fs::path& path, const std::string& text) {
    return WriteParts(path, {Part{text.data(), text.size()}});
}

bool ValidFolderName(const std::string& name) {
    if (name.empty() || name == "." || name == "..") {
        return false;
    }
    for (const char c : name) {
        if (c == '/' || c == '\\' || c == '\0') {
            return false;
        }
    }
    const fs::path path = PathOf(name);
    return path.is_relative() && path.filename() == path;
}

bool IsDictionaryFolderName(const std::string& name) {
    if (name.size() < 2 || name[0] != 'd') {
        return false;
    }
    for (std::size_t i = 1; i < name.size(); ++i) {
        if (name[i] < '0' || name[i] > '9') {
            return false;
        }
    }
    return true;
}

std::string U8(const fs::path& path) {
    const std::u8string text = path.u8string();
    return std::string(text.begin(), text.end());
}

void FillInfo(DictionaryInfo& out, const Json::Value& info) {
    out.title = info.String("title");
    out.revision = info.String("revision");
    out.author = info.String("author");
    out.index_url = info.String("indexUrl");
    out.download_url = info.String("downloadUrl");
    out.description = info.String("description");
    out.frequency_mode = info.String("frequencyMode");
    out.scope = info.String("scope");
    out.styles = info.String("styles");
    out.terms = static_cast<std::int64_t>(info.Number("terms"));
    out.metas = static_cast<std::int64_t>(info.Number("metas"));
    out.media = static_cast<std::int64_t>(info.Number("media"));
    out.kanji = static_cast<std::int64_t>(info.Number("kanji"));
}

template <typename Record>
struct Table {
    MappedFile file;
    std::uint32_t count = 0;

    [[nodiscard]] const Record& operator[](std::uint64_t at) const {
        return *reinterpret_cast<const Record*>(file.At(sizeof(Header) + at * sizeof(Record), sizeof(Record)));
    }

    bool Open(const fs::path& path, const char (&magic)[8]) {
        if (!file.Open(U8(path)) || file.Size() < sizeof(Header)) {
            return false;
        }
        Header header{};
        file.Copy(0, &header, sizeof header);
        if (std::memcmp(header.magic, magic, 8) != 0 || header.version != Version ||
            sizeof(Header) + static_cast<std::uint64_t>(header.count) * sizeof(Record) > file.Size()) {
            return false;
        }
        count = header.count;
        return true;
    }
};

} // namespace

/// A dictionary of the library, its files mapped.
struct Library::Loaded {
    DictionaryInfo info;
    MappedFile strings;
    Table<EntryRecord> entries;
    Table<DefinitionRecord> definitions;
    MappedFile definition_bytes;
    Table<KeyRecord> keys;
    Table<MetaRecord> metas;
    Table<KeyRecord> meta_keys;
    Table<MediaRecord> media;
    MappedFile media_bytes;
    Table<KanjiRecord> kanji; // none in a dictionary written before kanji were read
    Table<KeyRecord> kanji_keys;
    Table<MetaRecord> kanji_metas;
    Table<KeyRecord> kanji_meta_keys;
    std::string trained; // zdict.bin
    ZSTD_DDict* ddict = nullptr;
    bool ddict_tried = false;

    ~Loaded() {
        ZSTD_freeDDict(ddict);
    }

    [[nodiscard]] std::string_view String(std::uint32_t offset) const {
#ifdef READER_DICT_PAGED
        // The length (at most 5 bytes) first, then the text it says.
        if (offset >= strings.Size()) {
            return {};
        }
        const std::size_t left = strings.Size() - offset;
        const std::size_t head = std::min<std::size_t>(left, 5);
        const std::uint8_t* bytes = strings.At(offset, head);
        std::uint32_t length = 0;
        for (std::size_t i = 0; i < head; ++i) {
            if (i == 4 && (bytes[i] & 0x70) != 0) {
                return {};
            }
            length |= static_cast<std::uint32_t>(bytes[i] & 0x7F) << (7 * i);
            if ((bytes[i] & 0x80) == 0) {
                if (length > left - i - 1) {
                    return {};
                }
                return std::string_view(reinterpret_cast<const char*>(strings.At(offset + i + 1, length)), length);
            }
        }
        return {};
#else
        return StringAt(strings.Data(), strings.Size(), offset);
#endif
    }

    bool Open(const fs::path& folder) {
        const auto file = [&folder](const char* name) { return U8(folder / name); };
        if (!strings.Open(file("strings.bin")) || !entries.Open(folder / "entries.bin", EntriesMagic) ||
            !definitions.Open(folder / "defs.idx", DefinitionsMagic) || !definition_bytes.Open(file("defs.bin")) ||
            !keys.Open(folder / "keys.bin", KeysMagic) || !metas.Open(folder / "metas.bin", MetasMagic) ||
            !meta_keys.Open(folder / "meta_keys.bin", KeysMagic) || !media.Open(folder / "media.idx", MediaMagic)) {
            return false;
        }
        if (media.count > 0 && !media_bytes.Open(file("media.pack"))) {
            return false;
        }
        std::error_code ec;
        if (fs::exists(folder / "kanji.bin", ec) && !ec &&
            (!kanji.Open(folder / "kanji.bin", KanjiMagic) || !kanji_keys.Open(folder / "kanji_keys.bin", KeysMagic) ||
             !kanji_metas.Open(folder / "kanji_metas.bin", MetasMagic) ||
             !kanji_meta_keys.Open(folder / "kanji_meta_keys.bin", KeysMagic))) {
            return false;
        }
        ec.clear();
        if (fs::exists(folder / "zdict.bin", ec) && !ec) {
            trained = ReadFile(folder / "zdict.bin");
        }
        info.meta_mode = SampledMetaMode();
        return true;
    }

    /// The mode of most of up to 64 meta rows spread over the table (a kanji dictionary's own
    /// rows where it has no others).
    [[nodiscard]] std::string SampledMetaMode() const {
        const Table<MetaRecord>& rows = metas.count > 0 ? metas : kanji_metas;
        if (rows.count == 0) {
            return {};
        }
        const std::uint32_t samples = std::min<std::uint32_t>(rows.count, 64);
        std::vector<std::pair<std::string_view, int>> seen;
        for (std::uint32_t i = 0; i < samples; ++i) {
            const std::uint64_t at = static_cast<std::uint64_t>(i) * rows.count / samples;
            const std::string_view mode = String(rows[at].mode);
            auto it = std::find_if(seen.begin(), seen.end(), [&](const auto& one) { return one.first == mode; });
            if (it == seen.end()) {
                seen.emplace_back(mode, 1);
            } else {
                ++it->second;
            }
        }
        const auto most = std::max_element(seen.begin(), seen.end(),
                                           [](const auto& a, const auto& b) { return a.second < b.second; });
        return std::string(most->first);
    }

    /// Items of keys.bin (or meta_keys.bin) with this hash.
    template <typename Each>
    void ItemsOf(const Table<KeyRecord>& table, std::uint64_t hash, Each&& each) const {
        std::uint32_t at = 0;
        for (std::uint32_t left = table.count; left > 0;) {
            const std::uint32_t half = left / 2;
            if (table[at + half].hash < hash) {
                at += half + 1;
                left -= half + 1;
            } else {
                left = half;
            }
        }
        for (; at < table.count && table[at].hash == hash; ++at) {
            each(table[at].item);
        }
    }
};

/// terms.idx or metas.idx: every dictionary's keys in one table.
struct Library::Index {
    MappedFile file;
    std::uint64_t postings_at = 0;
    std::uint32_t mask = 0;
    std::uint64_t posting_count = 0;

    bool Open(const fs::path& path) {
        if (!file.Open(U8(path)) || file.Size() < sizeof(IndexHeader)) {
            return false;
        }
        IndexHeader header{};
        file.Copy(0, &header, sizeof header);
        if (std::memcmp(header.magic, IndexMagic, 8) != 0 || header.version != Version || header.buckets == 0 ||
            (header.buckets & (header.buckets - 1)) != 0) {
            return false;
        }
        const std::uint64_t bucket_bytes = static_cast<std::uint64_t>(header.buckets) * sizeof(IndexBucket);
        const std::uint64_t available = file.Size() - sizeof(IndexHeader);
        if (bucket_bytes > available || header.postings > (available - bucket_bytes) / sizeof(Posting)) {
            return false;
        }
        postings_at = sizeof(IndexHeader) + bucket_bytes;
        mask = header.buckets - 1;
        posting_count = header.postings;
        return true;
    }

    template <typename Each>
    void PostingsOf(std::uint64_t hash, Each&& each) const {
        const std::uint32_t limit = mask + 1;
        for (std::uint32_t probe = 0, at = static_cast<std::uint32_t>(hash) & mask; probe < limit;
             ++probe, at = (at + 1) & mask) {
            const IndexBucket& bucket = *reinterpret_cast<const IndexBucket*>(
                file.At(sizeof(IndexHeader) + static_cast<std::uint64_t>(at) * sizeof(IndexBucket), sizeof(IndexBucket)));
            if (bucket.count == 0) {
                return;
            }
            if (bucket.hash == hash) {
                if (bucket.start > posting_count || bucket.count > posting_count - bucket.start) {
                    return;
                }
                for (std::uint32_t i = 0; i < bucket.count; ++i) {
                    each(*reinterpret_cast<const Posting*>(
                        file.At(postings_at + (static_cast<std::uint64_t>(bucket.start) + i) * sizeof(Posting), sizeof(Posting))));
                }
                return;
            }
        }
    }
};

namespace {

/**
 * The library's lock between processes (Android's app and its game process both change it: the
 * dictionaries page, and a game's names dictionary as the game starts), held while the library
 * is changed. Within a process the library's mutex is taken first. Nothing on Windows, where one
 * program has the library.
 */
enum class LockMode { Exclusive, Shared };

class ProcessLock {
public:
    explicit ProcessLock(const std::string& folder, LockMode mode = LockMode::Exclusive) {
#ifndef _WIN32
        fd = ::open((folder + "/.lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd >= 0) {
            const int op = mode == LockMode::Shared ? LOCK_SH : LOCK_EX;
            while (::flock(fd, op) != 0 && errno == EINTR) {
            }
        }
#else
        (void)folder;
        (void)mode;
#endif
    }
    ~ProcessLock() {
#ifndef _WIN32
        if (fd >= 0) {
            ::flock(fd, LOCK_UN);
            ::close(fd);
        }
#endif
    }
    ProcessLock(const ProcessLock&) = delete;
    ProcessLock& operator=(const ProcessLock&) = delete;

private:
    int fd = -1;
};

/// library.json's and index.stamp's times, sizes and inodes: changed when another process saved either.
std::string StateOf(const fs::path& root) {
    std::string out;
    for (const char* name : {"library.json", "index.stamp"}) {
        const fs::path path = root / name;
        std::error_code error;
        const auto time = fs::last_write_time(path, error);
        const auto size = error ? 0 : fs::file_size(path, error);
        if (error) {
            out += "-;";
            continue;
        }
        out += std::to_string(static_cast<long long>(time.time_since_epoch().count())) + "/" + std::to_string(size);
#ifndef _WIN32
        struct stat st {};
        if (::stat(U8(path).c_str(), &st) == 0) {
            out += "/" + std::to_string(static_cast<unsigned long long>(st.st_ino));
        }
#endif
        out += ';';
    }
    return out;
}

} // namespace

Library::Library(std::string folder_) : folder{std::move(folder_)} {
    std::lock_guard lock(mutex);
    // For the benches: every dictionary asked on its own, as without the library's index.
    use_library_index = std::getenv("FUROSHIKI_DICT_EACH") == nullptr;
    std::error_code error;
    fs::create_directories(PathOf(folder), error);
    ProcessLock shared(folder);
    LoadLocked(true);
    RemoveLeftoversLocked();
}

void Library::RefreshLocked(bool have_lock) {
    MappedFile::NewRead();
    if (StateOf(PathOf(folder)) != seen_state) {
        LoadLocked(have_lock);
    }
}

Library::~Library() = default;

void Library::LoadLocked(bool have_lock) {
    std::optional<ProcessLock> read_lock;
    if (!have_lock) {
        read_lock.emplace(folder, LockMode::Shared);
    }
    const fs::path root = PathOf(folder);
    // Read before the files, so that a change made meanwhile is seen at the next call.
    seen_state = StateOf(root);
    // A dictionary's binary tables never change once imported; info.json may later learn update addresses.
    std::unordered_map<std::string, std::unique_ptr<Loaded>> open;
    for (auto& loaded : dictionaries) {
        open.emplace(loaded->info.folder, std::move(loaded));
    }
    dictionaries.clear();
    listed_folders.clear();
    unopened.clear();
    removing.clear();
    terms_index.reset();
    metas_index.reset();
    const fs::path manifest = root / "library.json";
    std::error_code exists_ec;
    const bool manifest_exists = fs::exists(manifest, exists_ec);
    // Whether library.json gave a list of dictionaries. A file that is missing, empty, cut short
    // or without a list says nothing about which dictionaries are installed.
    bool listed = false;
    if (!exists_ec && manifest_exists) {
        Json::Value library;
        if (Json::Parse(ReadFile(manifest), library) && library.type == Json::Value::Type::Object) {
            next_id = static_cast<std::int64_t>(library.Number("nextId", 1));
            if (const Json::Value* gone = library.Get("removing");
                gone != nullptr && gone->type == Json::Value::Type::Array) {
                for (const Json::Value& item : gone->array) {
                    if (item.type == Json::Value::Type::String && IsDictionaryFolderName(item.string)) {
                        removing.insert(item.string);
                    }
                }
            }
            if (const Json::Value* list = library.Get("dictionaries");
                list != nullptr && list->type == Json::Value::Type::Array) {
                listed = true;
                std::size_t position = 0;
                for (const Json::Value& item : list->array) {
                    auto loaded = std::make_unique<Loaded>();
                    loaded->info.id = static_cast<std::int64_t>(item.Number("id"));
                    loaded->info.folder = item.String("folder");
                    loaded->info.enabled = item.Bool("enabled", true);
                    if (!ValidFolderName(loaded->info.folder)) {
                        continue;
                    }
                    listed_folders.insert(loaded->info.folder);
                    removing.erase(loaded->info.folder);
                    next_id = std::max(next_id, loaded->info.id + 1);
                    const std::size_t place = position++;
                    if (const auto kept = open.find(loaded->info.folder); kept != open.end() && kept->second) {
                        std::unique_ptr<Loaded> same = std::move(kept->second);
                        same->info.id = loaded->info.id;
                        same->info.enabled = loaded->info.enabled;
                        if (same->info.index_url.empty()) {
                            Json::Value info;
                            if (Json::Parse(ReadFile(root / PathOf(loaded->info.folder) / "info.json"), info)) {
                                same->info.index_url = info.String("indexUrl");
                                same->info.download_url = info.String("downloadUrl");
                            }
                        }
                        dictionaries.push_back(std::move(same));
                        continue;
                    }
                    Json::Value info;
                    const fs::path path = root / PathOf(loaded->info.folder);
                    if (!Json::Parse(ReadFile(path / "info.json"), info) || !loaded->Open(path)) {
                        // Its files cannot be read now. It is not shown, and it stays listed
                        // (SaveLocked writes it back), so that its folder is never taken for a
                        // removed dictionary's.
                        unopened.push_back(Unopened{place, loaded->info.id, loaded->info.folder, loaded->info.enabled,
                                                    item.String("title")});
                        continue;
                    }
                    FillInfo(loaded->info, info);
                    dictionaries.push_back(std::move(loaded));
                }
            }
        }
    }
    manifest_damaged = !listed && (exists_ec || manifest_exists);
    if (!listed) {
        // Nothing is known to have been removed either.
        removing.clear();
        AdoptFoldersLocked();
    }
    for (std::size_t i = 0; i < dictionaries.size(); ++i) {
        dictionaries[i]->info.priority = static_cast<int>(i);
    }
    OpenIndexLocked();
}

void Library::AdoptFoldersLocked() {
    const fs::path root = PathOf(folder);
    std::vector<std::pair<std::int64_t, std::string>> found;
    std::error_code error;
    for (const fs::directory_entry& entry : fs::directory_iterator(root, error)) {
        const std::string name = U8(entry.path().filename());
        std::error_code dir_ec;
        if (IsDictionaryFolderName(name) && name.size() <= 19 && entry.is_directory(dir_ec) && !dir_ec) {
            found.emplace_back(std::atoll(name.c_str() + 1), name);
        }
    }
    // In the order they were imported: the order the user gave them is not known any more.
    std::sort(found.begin(), found.end());
    for (const auto& [id, name] : found) {
        next_id = std::max(next_id, id + 1);
        auto loaded = std::make_unique<Loaded>();
        Json::Value info;
        const fs::path path = root / PathOf(name);
        if (id <= 0 || !Json::Parse(ReadFile(path / "info.json"), info) || !loaded->Open(path)) {
            continue; // not a whole dictionary: its folder stays where it is
        }
        loaded->info.id = id;
        loaded->info.folder = name;
        loaded->info.enabled = true;
        FillInfo(loaded->info, info);
        listed_folders.insert(name);
        dictionaries.push_back(std::move(loaded));
    }
}

void Library::RemoveLeftoversLocked() {
    const fs::path root = PathOf(folder);
    std::error_code error;
    const std::size_t recorded = removing.size();
    for (const fs::directory_entry& entry : fs::directory_iterator(root, error)) {
        const std::string name = U8(entry.path().filename());
        std::error_code dir_ec;
        if (!entry.is_directory(dir_ec) || dir_ec || listed_folders.contains(name)) {
            continue;
        }
        std::error_code ignored;
        if (name.starts_with(".import-")) {
            // Another process may be writing it now: only one a day old is a leftover.
            const auto age = fs::file_time_type::clock::now() - fs::last_write_time(entry.path(), ignored);
            if (!ignored && age > std::chrono::hours(24)) {
                fs::remove_all(entry.path(), ignored);
            }
        } else if (removing.contains(name)) {
            // library.json recorded this removal in the save that stopped listing the folder.
            // Any other unlisted folder is kept: it may be a dictionary restored from a backup,
            // or one whose listing was lost.
            fs::remove_all(entry.path(), ignored);
            if (!ignored) {
                removing.erase(name);
            }
        }
    }
    if (removing.size() != recorded && !manifest_damaged) {
        SaveLocked(); // the finished removals are no longer recorded
    }
}

void Library::RemoveFoldersLocked(const std::vector<std::string>& folders) {
    bool finished = false;
    for (const std::string& name : folders) {
        std::error_code error;
        fs::remove_all(PathOf(folder) / PathOf(name), error);
        if (!error) {
            finished = removing.erase(name) > 0 || finished;
        }
    }
    if (finished) {
        // The record of a finished removal is taken out of library.json, so that a folder of
        // that name put there later (from a backup) is not removed. Nothing depends on this
        // save succeeding: SaveLocked leaves out the record of any folder that is gone.
        SaveLocked();
    }
}

void Library::OpenIndexLocked() {
    const fs::path root = PathOf(folder);
    covered.clear();
    terms_index = std::make_unique<Index>();
    metas_index = std::make_unique<Index>();
    if (!terms_index->Open(root / "terms.idx") || !metas_index->Open(root / "metas.idx")) {
        terms_index.reset();
        metas_index.reset();
        return;
    }
    std::istringstream stamp(ReadFile(root / "index.stamp"));
    std::string line;
    while (std::getline(stamp, line)) {
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const std::int64_t id = std::atoll(line.c_str());
        // Only if it is still that folder: a dictionary imported again under the same id is not.
        for (const auto& loaded : dictionaries) {
            if (loaded->info.id == id && loaded->info.folder == line.substr(colon + 1)) {
                covered.push_back(id);
            }
        }
    }
    std::sort(covered.begin(), covered.end());
}

bool Library::SaveLocked() {
    const fs::path root = PathOf(folder);
    const auto line = [](std::int64_t id, const std::string& name, bool enabled, const std::string& title) {
        return "    {\"id\": " + std::to_string(id) + ", \"folder\": " + Json::Quote(name) + ", \"enabled\": " +
               (enabled ? "true" : "false") + ", \"title\": " + Json::Quote(title) + "}";
    };
    std::vector<std::string> lines;
    for (std::size_t i = 0; i < dictionaries.size(); ++i) {
        const DictionaryInfo& info = dictionaries[i]->info;
        lines.push_back(line(info.id, info.folder, info.enabled, info.title));
        dictionaries[i]->info.priority = static_cast<int>(i);
    }
    // The dictionaries that could not be opened go back where they were (they are in the order
    // of their places).
    for (const Unopened& kept : unopened) {
        lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(std::min(kept.position, lines.size())),
                     line(kept.id, kept.folder, kept.enabled, kept.title));
    }
    std::string out = "{\n  \"format\": " + std::to_string(Version) + ",\n  \"nextId\": " + std::to_string(next_id) +
                      ",\n  \"dictionaries\": [";
    for (std::size_t i = 0; i < lines.size(); ++i) {
        out += i == 0 ? "\n" : ",\n";
        out += lines[i];
    }
    out += "\n  ]";
    // The removals still to be finished: a folder that is already gone needs no record.
    std::string gone;
    for (const std::string& name : removing) {
        std::error_code exists_ec;
        if (fs::exists(root / PathOf(name), exists_ec) || exists_ec) {
            gone += gone.empty() ? "" : ", ";
            gone += Json::Quote(name);
        }
    }
    if (!gone.empty()) {
        out += ",\n  \"removing\": [" + gone + "]";
    }
    out += "\n}\n";
    if (manifest_damaged) {
        // The file there could not be read as a library. It is kept beside the new one, for
        // whoever wants the order and switches it held.
        std::error_code copy_ec;
        fs::copy_file(root / "library.json", root / "library.json.damaged", fs::copy_options::overwrite_existing,
                      copy_ec);
        if (copy_ec) {
            return false;
        }
    }
    if (!WriteWhole(root / "library.json", out)) {
        return false;
    }
    manifest_damaged = false;
    listed_folders.clear();
    for (const auto& loaded : dictionaries) {
        listed_folders.insert(loaded->info.folder);
    }
    for (const Unopened& kept : unopened) {
        listed_folders.insert(kept.folder);
    }
    seen_state = StateOf(PathOf(folder)); // this process's own change is not read again
    return true;
}

void Library::BuildIndexLocked() {
    const fs::path root = PathOf(folder);
    std::string stamp;
    for (const auto& loaded : dictionaries) {
        stamp += std::to_string(loaded->info.id) + ":" + loaded->info.folder + "\n";
    }
    terms_index.reset();
    metas_index.reset();
    covered.clear();
    std::error_code error;
    fs::remove(root / "index.stamp", error);
    // Every dictionary's keys are sorted by hash: merged in one pass.
    const auto build = [&](const char* name, Table<KeyRecord> Loaded::* member) {
        struct Keys {
            const Table<KeyRecord>* table;
            std::uint32_t next = 0; // the first one not in `piece` yet
            std::vector<KeyRecord> piece;
            std::size_t at = 0;

            bool Fill() {
                constexpr std::uint32_t Piece = 4096;
                piece.resize(std::min(Piece, table->count - next));
                if (piece.empty()) {
                    return false;
                }
                table->file.Copy(sizeof(Header) + static_cast<std::uint64_t>(next) * sizeof(KeyRecord), piece.data(),
                                 piece.size() * sizeof(KeyRecord));
                next += static_cast<std::uint32_t>(piece.size());
                at = 0;
                return true;
            }
        };
        struct Cursor {
            KeyRecord key;
            std::uint32_t dictionary;
            std::size_t keys;
        };
        std::vector<Keys> sources;
        const auto later = [](const Cursor& a, const Cursor& b) {
            return a.key.hash != b.key.hash ? a.key.hash > b.key.hash : a.dictionary > b.dictionary;
        };
        std::priority_queue<Cursor, std::vector<Cursor>, decltype(later)> queue(later);
        std::uint64_t total = 0;
        for (const auto& loaded : dictionaries) {
            const Table<KeyRecord>& keys = (*loaded).*member;
            if (keys.count > 0) {
                sources.push_back(Keys{&keys, 0, {}, 0});
                sources.back().Fill();
                queue.push(Cursor{sources.back().piece[0], static_cast<std::uint32_t>(loaded->info.id), sources.size() - 1});
                total += keys.count;
            }
        }
        std::vector<Posting> postings;
        postings.reserve(static_cast<std::size_t>(total));
        std::vector<std::pair<std::uint64_t, std::uint32_t>> groups; // hash, first posting
        while (!queue.empty()) {
            Cursor cursor = queue.top();
            queue.pop();
            if (groups.empty() || groups.back().first != cursor.key.hash) {
                groups.emplace_back(cursor.key.hash, static_cast<std::uint32_t>(postings.size()));
            }
            postings.push_back(Posting{cursor.dictionary, cursor.key.item});
            Keys& from = sources[cursor.keys];
            if (++from.at < from.piece.size() || from.Fill()) {
                cursor.key = from.piece[from.at];
                queue.push(cursor);
            }
        }
        const std::uint64_t target = static_cast<std::uint64_t>(groups.size()) + groups.size() / 2;
        if (target > (1ull << 30)) {
            return false;
        }
        std::uint32_t buckets = 16;
        while (buckets < target) {
            buckets <<= 1;
        }
        std::vector<IndexBucket> table(buckets, IndexBucket{0, 0, 0});
        for (std::size_t g = 0; g < groups.size(); ++g) {
            const std::uint32_t start = groups[g].second;
            const std::uint32_t stop = g + 1 < groups.size() ? groups[g + 1].second : static_cast<std::uint32_t>(postings.size());
            std::uint32_t at = static_cast<std::uint32_t>(groups[g].first) & (buckets - 1);
            while (table[at].count != 0) {
                at = (at + 1) & (buckets - 1);
            }
            table[at] = IndexBucket{groups[g].first, start, stop - start};
        }
        IndexHeader header{};
        std::memcpy(header.magic, IndexMagic, 8);
        header.version = Version;
        header.buckets = buckets;
        header.postings = postings.size();
        // The header, the buckets and the postings go to the file one after the other, with no
        // copy of them in between.
        return WriteParts(root / name, {Part{&header, sizeof header},
                                        Part{table.data(), table.size() * sizeof(IndexBucket)},
                                        Part{postings.data(), postings.size() * sizeof(Posting)}});
    };
    if (!build("terms.idx", &Loaded::keys) || !build("metas.idx", &Loaded::meta_keys)) {
        return; // each dictionary is then asked on its own
    }
    WriteWhole(root / "index.stamp", stamp);
    seen_state = StateOf(root);
    OpenIndexLocked();
}

void Library::Compact() {
    std::lock_guard lock(mutex);
    ProcessLock shared(folder);
    RefreshLocked(true);
    BuildIndexLocked();
}

int Library::Uncovered() {
    std::lock_guard lock(mutex);
    RefreshLocked();
    int count = 0;
    for (const auto& loaded : dictionaries) {
        if (!std::binary_search(covered.begin(), covered.end(), loaded->info.id)) {
            ++count;
        }
    }
    return count;
}

Library::Loaded* Library::FindLocked(std::int64_t id) {
    for (const auto& loaded : dictionaries) {
        if (loaded->info.id == id) {
            return loaded.get();
        }
    }
    return nullptr;
}

std::vector<DictionaryInfo> Library::Dictionaries() {
    std::lock_guard lock(mutex);
    RefreshLocked();
    std::vector<DictionaryInfo> out;
    for (const auto& loaded : dictionaries) {
        out.push_back(loaded->info);
    }
    return out;
}

bool Library::HasEnabled() {
    std::lock_guard lock(mutex);
    RefreshLocked();
    return std::any_of(dictionaries.begin(), dictionaries.end(),
                       [](const auto& loaded) { return loaded->info.enabled; });
}

std::string TitleWithoutDate(std::string_view title) {
    const auto digit = [](char c) { return c >= '0' && c <= '9'; };
    const auto trim = [](std::string_view& text, std::string_view off) {
        while (!text.empty() && off.find(text.back()) != std::string_view::npos) {
            text.remove_suffix(1);
        }
    };
    std::string_view rest = title;
    trim(rest, " ])");
    // The date's figures from its end: day, month, year, with one kind of separator or none.
    std::string figures;
    char between = 0;
    while (!rest.empty() && figures.size() < 8) {
        const char c = rest.back();
        if (digit(c)) {
            figures.insert(figures.begin(), c);
        } else if ((c == '-' || c == '.' || c == '/' || c == '_') && (figures.size() == 2 || figures.size() == 4) &&
                   (figures.size() == 2 ? between == 0 : between == c)) {
            between = c;
        } else {
            return std::string(title);
        }
        rest.remove_suffix(1);
    }
    const std::string century = figures.substr(0, 2);
    if (figures.size() != 8 || (century != "19" && century != "20") || figures.substr(4, 2) < "01" ||
        figures.substr(4, 2) > "12" || figures.substr(6) < "01" || figures.substr(6) > "31" ||
        (!rest.empty() && digit(rest.back()))) {
        return std::string(title);
    }
    trim(rest, " -_.([");
    return rest.empty() ? std::string(title) : std::string(rest);
}

bool Library::SetEnabled(std::int64_t id, bool enabled) {
    return SetEnabled(std::vector<std::int64_t>{id}, enabled);
}

bool Library::SetOrder(const std::vector<std::int64_t>& ids) {
    std::lock_guard lock(mutex);
    ProcessLock shared(folder);
    RefreshLocked(true);
    std::vector<std::unique_ptr<Loaded>> ordered;
    for (const std::int64_t id : ids) {
        for (auto& loaded : dictionaries) {
            if (loaded && loaded->info.id == id) {
                ordered.push_back(std::move(loaded));
            }
        }
    }
    for (auto& loaded : dictionaries) {
        if (loaded) {
            ordered.push_back(std::move(loaded));
        }
    }
    dictionaries = std::move(ordered);
    if (!SaveLocked()) {
        LoadLocked(true); // as last saved
        return false;
    }
    return true;
}

bool Library::TakePlace(std::int64_t id, std::int64_t old_id) {
    std::lock_guard lock(mutex);
    ProcessLock shared(folder);
    RefreshLocked(true);
    const auto at = [this](std::int64_t wanted) {
        return std::find_if(dictionaries.begin(), dictionaries.end(),
                            [wanted](const auto& loaded) { return loaded->info.id == wanted; });
    };
    if (id == old_id || at(id) == dictionaries.end() || at(old_id) == dictionaries.end()) {
        return false;
    }
    std::iter_swap(at(id), at(old_id));
    const auto old = at(old_id);
    (*at(id))->info.enabled = (*old)->info.enabled;
    const std::string gone = (*old)->info.folder;
    dictionaries.erase(old); // its files are unmapped before the folder goes
    removing.insert(gone);
    if (!SaveLocked()) {
        removing.erase(gone);
        LoadLocked(true); // as last saved
        return false;
    }
    RemoveFoldersLocked({gone});
    return true;
}

bool Library::Delete(std::int64_t id) {
    return Delete(std::vector<std::int64_t>{id});
}

bool Library::SetEnabled(const std::vector<std::int64_t>& ids, bool enabled) {
    std::lock_guard lock(mutex);
    ProcessLock shared(folder);
    RefreshLocked(true);
    bool any = false;
    for (const std::int64_t id : ids) {
        if (Loaded* loaded = FindLocked(id)) {
            any = any || loaded->info.enabled != enabled;
            loaded->info.enabled = enabled;
        }
    }
    if (any && !SaveLocked()) {
        LoadLocked(true); // as last saved
        return false;
    }
    return true;
}

bool Library::Delete(const std::vector<std::int64_t>& ids) {
    std::lock_guard lock(mutex);
    ProcessLock shared(folder);
    RefreshLocked(true);
    std::vector<std::string> gone;
    for (const std::int64_t id : ids) {
        const auto found = std::find_if(dictionaries.begin(), dictionaries.end(),
                                        [id](const auto& loaded) { return loaded->info.id == id; });
        if (found != dictionaries.end()) {
            gone.push_back((*found)->info.folder);
            dictionaries.erase(found); // its files are unmapped before the folder goes
        }
    }
    if (gone.empty()) {
        return true;
    }
    removing.insert(gone.begin(), gone.end());
    if (!SaveLocked()) {
        // Nothing is removed from disk while library.json still lists it.
        LoadLocked(true);
        return false;
    }
    // A crash from here on leaves folders that library.json records as being removed: the next
    // opening removes them.
    RemoveFoldersLocked(gone);
    return true;
}

bool Library::AddUpdateAddressesLocked(const std::string& title, const std::string& index_url, const std::string& download_url) {
    // Backfill update URLs on an already-installed dictionary that was imported before update
    // tracking existed; re-importing such a dictionary rejects it as already installed, so its
    // index and download URLs are recorded here.
    bool added = false;
    for (auto& loaded : dictionaries) {
        if (loaded->info.title != title || !loaded->info.index_url.empty() || !loaded->info.scope.empty()) {
            continue;
        }
        Detail::Written written;
        written.title = loaded->info.title;
        written.revision = loaded->info.revision;
        written.author = loaded->info.author;
        written.index_url = index_url;
        written.download_url = download_url;
        written.description = loaded->info.description;
        written.frequency_mode = loaded->info.frequency_mode;
        written.scope = loaded->info.scope;
        written.styles = loaded->info.styles;
        written.terms = loaded->info.terms;
        written.metas = loaded->info.metas;
        written.media = loaded->info.media;
        written.kanji = loaded->info.kanji;
        const fs::path path = PathOf(folder) / PathOf(loaded->info.folder) / "info.json";
        if (!WriteWhole(path, Detail::InfoJson(written, loaded->info.id))) {
            continue;
        }
        loaded->info.index_url = index_url;
        loaded->info.download_url = download_url;
        added = true;
        break;
    }
    if (added) {
        SaveLocked();
    }
    return added;
}

ImportResult Library::Import(const std::string& zip_path, const ImportOptions& options) {
    return ImportWith(options, [&zip_path](const std::string& folder, const ImportOptions& given,
                                           const std::function<bool(const std::string&)>& taken) {
        return Detail::WriteDictionary(zip_path, folder, given, taken);
    });
}

ImportResult Library::ImportFrom(Source& source, const ImportOptions& options) {
    return ImportWith(options, [&source](const std::string& folder, const ImportOptions& given,
                                         const std::function<bool(const std::string&)>& taken) {
        return Detail::WriteDictionaryFrom(source, folder, given, taken);
    });
}

namespace {

std::string NewImportFolder() {
    std::random_device random;
    return ".import-" + std::to_string(random()) + "-" + std::to_string(random());
}

} // namespace

bool Library::BeginImport(Detail::Steps& steps, const std::string& zip_path, std::int64_t replace_id) {
    DropImport();
    replacing = replace_id;
    importing = U8(PathOf(folder) / NewImportFolder());
    return steps.Open(zip_path, [this, replace_id](const std::string& title) { return Taken(title, replace_id); }) && steps.Train() && steps.Write(importing);
}

ImportResult Library::EndImport(Detail::Steps& steps) {
    const Detail::Written written = steps.Finish();
    ImportOptions options;
    options.replace_id = std::exchange(replacing, 0);
    return Join(written, std::exchange(importing, {}), options);
}

void Library::DropImport() {
    if (!importing.empty()) {
        std::error_code error;
        fs::remove_all(PathOf(std::exchange(importing, {})), error);
    }
}

bool Library::Taken(const std::string& title, std::int64_t replace_id) {
    std::lock_guard lock(mutex);
    RefreshLocked();
    return std::any_of(dictionaries.begin(), dictionaries.end(), [&title, replace_id](const auto& loaded) {
        return loaded->info.title == title && (replace_id <= 0 || loaded->info.id != replace_id);
    });
}

ImportResult Library::ImportWith(
    const ImportOptions& options,
    const std::function<Detail::Written(const std::string&, const ImportOptions&,
                                        const std::function<bool(const std::string&)>&)>& write) {
    // Its id is taken when it joins the library (another process may import meanwhile).
    const std::string work = U8(PathOf(folder) / NewImportFolder());
    ImportOptions given = options;
    if (const char* ahead = std::getenv("FUROSHIKI_DICT_AHEAD_MB")) { // for the benches
        const long long mb = std::atoll(ahead);
        if (mb > 0) {
            given.ahead_bytes = mb * 1024 * 1024;
        }
    }
    return Join(write(work, given, [this, &options](const std::string& title) {
        return !options.replace_same_title && Taken(title, options.replace_id);
    }), work, options);
}

void Library::NoteSameTitleLocked(const Detail::Written& written, ImportResult& result) const {
    for (const auto& loaded : dictionaries) {
        if (loaded->info.title == written.title) {
            result.same_title_id = loaded->info.id;
            result.newer = loaded->info.revision != written.revision;
            return;
        }
    }
}

ImportResult Library::Join(const Detail::Written& written, const std::string& written_to, const ImportOptions& options) {
    ImportResult result;
    const fs::path root = PathOf(folder);
    const fs::path work = PathOf(written_to);
    result.title = written.title;
    result.already_there = written.already_there;
    result.not_dictionary = written.not_dictionary;
    std::error_code error;
    if (!written.ok) {
        fs::remove_all(work, error);
        result.error = written.error;
        if (written.already_there && options.replace_id <= 0) {
            std::lock_guard lock(mutex);
            ProcessLock shared(folder);
            RefreshLocked(true);
            NoteSameTitleLocked(written, result);
            if (written.index_url.empty()) {
                return result;
            }
            result.update_address_added = AddUpdateAddressesLocked(written.title, written.index_url, written.download_url);
        }
        return result;
    }
    if (options.before_join) {
        options.before_join();
    }
    if (options.keep_going && !options.keep_going()) {
        fs::remove_all(work, error);
        result.error = "Import cancelled";
        return result;
    }
    std::lock_guard lock(mutex);
    ProcessLock shared(folder);
    RefreshLocked(true);
    std::int64_t replace_id = options.replace_id;
    if (replace_id <= 0 && options.replace_same_title) {
        NoteSameTitleLocked(written, result);
        replace_id = std::exchange(result.same_title_id, 0);
        result.newer = false;
    }
    if (std::any_of(dictionaries.begin(), dictionaries.end(), [&](const auto& loaded) {
            return loaded->info.title == written.title && (replace_id <= 0 || loaded->info.id != replace_id);
        })) {
        fs::remove_all(work, error);
        result.already_there = true;
        NoteSameTitleLocked(written, result);
        result.error = "\"" + written.title + "\" is already installed";
        if (!written.index_url.empty() && options.replace_id <= 0) {
            result.update_address_added = AddUpdateAddressesLocked(written.title, written.index_url, written.download_url);
        }
        return result;
    }
    auto old_it = dictionaries.end();
    if (replace_id > 0) {
        old_it = std::find_if(dictionaries.begin(), dictionaries.end(),
                              [&](const auto& loaded) { return loaded->info.id == replace_id; });
        if (old_it == dictionaries.end()) {
            fs::remove_all(work, error);
            result.error = "The dictionary to replace is no longer installed";
            return result;
        }
    }
    // A folder of that number may be there without being listed (kept by an earlier opening).
    std::int64_t id = next_id;
    for (std::error_code exists_ec; fs::exists(root / ("d" + std::to_string(id)), exists_ec); ++id) {
    }
    if (!WriteWhole(work / "info.json", Detail::InfoJson(written, id))) {
        fs::remove_all(work, error);
        result.error = "Couldn't save dictionary files (is the disk full?)";
        return result;
    }
    const std::string name = "d" + std::to_string(id);
    fs::rename(work, root / name, error);
    if (error) {
        fs::remove_all(work, error);
        result.error = "Couldn't move the dictionary into the library";
        return result;
    }
    auto loaded = std::make_unique<Loaded>();
    if (!loaded->Open(root / name)) {
        fs::remove_all(root / name, error);
        result.error = "Couldn't open the dictionary after importing it";
        return result;
    }
    loaded->info.id = id;
    loaded->info.folder = name;
    loaded->info.title = written.title;
    loaded->info.revision = written.revision;
    loaded->info.author = written.author;
    loaded->info.index_url = written.index_url;
    loaded->info.download_url = written.download_url;
    loaded->info.description = written.description;
    loaded->info.frequency_mode = written.frequency_mode;
    loaded->info.scope = written.scope;
    loaded->info.styles = written.styles;
    loaded->info.terms = written.terms;
    loaded->info.metas = written.metas;
    loaded->info.media = written.media;
    loaded->info.kanji = written.kanji;
    std::unique_ptr<Loaded> replaced;
    std::vector<std::string> gone;
    if (old_it != dictionaries.end()) {
        loaded->info.enabled = (*old_it)->info.enabled;
        gone.push_back((*old_it)->info.folder);
        replaced = std::move(*old_it);
        *old_it = std::move(loaded);
    } else {
        dictionaries.push_back(std::move(loaded));
    }
    // A listed dictionary of this title whose files could not be opened is replaced by this import.
    const std::vector<Unopened> unopened_before = unopened;
    std::erase_if(unopened, [&](const Unopened& kept) {
        if (kept.title != written.title) {
            return false;
        }
        gone.push_back(kept.folder);
        return true;
    });
    removing.insert(gone.begin(), gone.end());
    const std::int64_t saved_next_id = next_id;
    next_id = id + 1;
    if (!SaveLocked()) {
        if (replaced) {
            *old_it = std::move(replaced);
        } else {
            dictionaries.pop_back();
        }
        unopened = unopened_before;
        for (const std::string& kept : gone) {
            removing.erase(kept);
        }
        next_id = saved_next_id;
        fs::remove_all(root / name, error);
        result.error = "Couldn't save the dictionary list (is the disk full?)";
        return result;
    }
    replaced.reset(); // unmap the old files before removing their folder
    RemoveFoldersLocked(gone);
    result.ok = true;
    result.id = id;
    if (replace_id <= 0) {
        const std::string plain = TitleWithoutDate(written.title);
        for (const auto& other : dictionaries) {
            if (other->info.id != id && TitleWithoutDate(other->info.title) == plain) {
                result.older_edition_id = other->info.id;
                break;
            }
        }
    }
    result.terms = written.terms;
    result.metas = written.metas;
    result.media = written.media;
    result.kanji = written.kanji;
    return result;
}

void Library::UseLibraryIndex(bool use) {
    std::lock_guard lock(mutex);
    use_library_index = use;
}

/// A key that is no reading: nothing but long-vowel marks, middle dots, dashes and spaces. Some
/// dictionaries put "ー" where an entry has no reading (two Pixiv dictionaries: 9,128 entries
/// each), so that a scan beginning with ー found them all (18,271 rows, 20 ms, 24 entries shown
/// that have nothing to do with it). Such a key finds terms by their expression only.
bool Library::FillerReading(std::string_view key) {
    static const std::string_view fillers[] = {"\xE3\x83\xBC", // ー
                                               "\xEF\xBD\xB0", // ｰ
                                               "\xE3\x83\xBB", // ・
                                               "\xE3\x80\x9C", // 〜
                                               "\xEF\xBD\x9E", // ～
                                               "\xE2\x80\x95", // ―
                                               "\xEF\xBC\x8D", // －
                                               "\xE3\x80\x80", // an ideographic space
                                               "-", "~", " "};
    if (key.empty()) {
        return false;
    }
    while (!key.empty()) {
        bool found = false;
        for (const std::string_view filler : fillers) {
            if (key.starts_with(filler)) {
                key.remove_prefix(filler.size());
                found = true;
                break;
            }
        }
        if (!found) {
            return false;
        }
    }
    return true;
}

std::vector<Term> Library::FindTerms(const std::vector<std::string>& keys, const std::string& game) {
    std::lock_guard lock(mutex);
    RefreshLocked();
    std::vector<Term> out;
    if (keys.empty()) {
        return out;
    }
    std::string wanted_scope = game;
    std::transform(wanted_scope.begin(), wanted_scope.end(), wanted_scope.begin(),
                   [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    wanted_scope = "|" + wanted_scope + "|";
    std::unordered_map<std::uint32_t, const Loaded*> usable;
    for (const auto& loaded : dictionaries) {
        const DictionaryInfo& info = loaded->info;
        if (info.enabled && (info.scope.empty() || info.scope.find(wanted_scope) != std::string::npos)) {
            usable.emplace(static_cast<std::uint32_t>(info.id), loaded.get());
        }
    }
    if (usable.empty()) {
        return out;
    }
    std::unordered_set<std::uint64_t> seen;
    const auto term_of = [](const Loaded& loaded, std::uint32_t entry) {
        const EntryRecord& record = loaded.entries[entry];
        Term term;
        term.dictionary_id = loaded.info.id;
        term.entry = entry;
        term.dictionary = loaded.info.title;
        term.priority = loaded.info.priority;
        term.expression = loaded.String(record.expression);
        term.reading = loaded.String(record.reading);
        term.definition_tags = loaded.String(record.definition_tags);
        term.rules = loaded.String(record.rules);
        term.score = record.score;
        term.sequence = record.sequence;
        term.term_tags = loaded.String(record.term_tags);
        term.scoped = !loaded.info.scope.empty();
        return term;
    };
    // As SQLite read them: a few hundred keys at a time, each in byte order, by expression
    // and then by reading, a key's rows by dictionary and entry.
    constexpr std::size_t Chunk = 400;
    for (std::size_t from = 0; from < keys.size(); from += Chunk) {
        std::vector<std::string> chunk(keys.begin() + static_cast<std::ptrdiff_t>(from),
                                       keys.begin() + static_cast<std::ptrdiff_t>(std::min(keys.size(), from + Chunk)));
        std::sort(chunk.begin(), chunk.end());
        chunk.erase(std::unique(chunk.begin(), chunk.end()), chunk.end());
        std::vector<std::vector<std::pair<std::uint32_t, std::uint32_t>>> found(chunk.size());
        for (std::size_t k = 0; k < chunk.size(); ++k) {
            const std::uint64_t hash = Hash(chunk[k]);
            auto& items = found[k];
            const bool indexed = use_library_index && terms_index;
            if (indexed) {
                terms_index->PostingsOf(hash, [&](const Posting& posting) {
                    if (usable.contains(posting.dictionary)) {
                        items.emplace_back(posting.dictionary, posting.item);
                    }
                });
            }
            for (const auto& [id, loaded] : usable) {
                if (!indexed || !std::binary_search(covered.begin(), covered.end(), static_cast<std::int64_t>(id))) {
                    loaded->ItemsOf(loaded->keys, hash, [&, id = id](std::uint32_t item) { items.emplace_back(id, item); });
                }
            }
            std::sort(items.begin(), items.end());
        }
        for (const bool by_reading : {false, true}) {
            for (std::size_t k = 0; k < chunk.size(); ++k) {
                if (by_reading && FillerReading(chunk[k])) {
                    continue;
                }
                for (const auto& [id, item] : found[k]) {
                    const Loaded& loaded = *usable.at(id);
                    if (item >= loaded.entries.count) {
                        continue;
                    }
                    const EntryRecord& record = loaded.entries[item];
                    const std::string_view field = loaded.String(by_reading ? record.reading : record.expression);
                    if (field != chunk[k]) {
                        continue;
                    }
                    if (!seen.insert((static_cast<std::uint64_t>(id) << 32) | item).second) {
                        continue;
                    }
                    out.push_back(term_of(loaded, item));
                }
            }
        }
    }
    return out;
}

std::string Library::Definition(std::int64_t dictionary_id, std::uint32_t entry) {
    std::lock_guard lock(mutex);
    Loaded* loaded = FindLocked(dictionary_id);
    if (loaded == nullptr) {
        RefreshLocked();
        loaded = FindLocked(dictionary_id);
    }
    if (loaded == nullptr || entry >= loaded->entries.count) {
        return "[]";
    }
    const std::uint32_t index = loaded->entries[entry].definition;
    if (index >= loaded->definitions.count) {
        return "[]";
    }
    const DefinitionRecord& record = loaded->definitions[index];
    const std::size_t file_size = loaded->definition_bytes.Size();
    if (record.offset > file_size || record.stored_size > file_size - record.offset) {
        return "[]";
    }
    const char* bytes = reinterpret_cast<const char*>(loaded->definition_bytes.At(record.offset, record.stored_size));
    const std::uint32_t size = record.size & ~Compressed;
    if ((record.size & Compressed) == 0) {
        return std::string(bytes, record.stored_size);
    }
    constexpr std::uint32_t MaxDefinitionBytes = 64u * 1024 * 1024;
    if (size > MaxDefinitionBytes) {
        return "[]";
    }
    thread_local std::unique_ptr<ZSTD_DCtx, decltype(&ZSTD_freeDCtx)> context(ZSTD_createDCtx(), ZSTD_freeDCtx);
    if (!context) {
        return "[]";
    }
    if (!loaded->trained.empty() && !loaded->ddict_tried) {
        loaded->ddict_tried = true;
        loaded->ddict = ZSTD_createDDict(loaded->trained.data(), loaded->trained.size());
    }
    std::string out(size, '\0');
    const std::size_t made =
        loaded->ddict != nullptr
            ? ZSTD_decompress_usingDDict(context.get(), out.data(), out.size(), bytes, record.stored_size, loaded->ddict)
            : ZSTD_decompressDCtx(context.get(), out.data(), out.size(), bytes, record.stored_size);
    if (ZSTD_isError(made) || made != size) {
        return "[]";
    }
    return out;
}

std::vector<Meta> Library::FindMeta(const std::vector<std::string>& expressions) {
    std::lock_guard lock(mutex);
    RefreshLocked();
    std::vector<Meta> out;
    std::unordered_map<std::uint32_t, const Loaded*> usable;
    for (const auto& loaded : dictionaries) {
        if (loaded->info.enabled) {
            usable.emplace(static_cast<std::uint32_t>(loaded->info.id), loaded.get());
        }
    }
    if (usable.empty() || expressions.empty()) {
        return out;
    }
    constexpr std::size_t Chunk = 400;
    for (std::size_t from = 0; from < expressions.size(); from += Chunk) {
        std::vector<std::string> chunk(
            expressions.begin() + static_cast<std::ptrdiff_t>(from),
            expressions.begin() + static_cast<std::ptrdiff_t>(std::min(expressions.size(), from + Chunk)));
        std::sort(chunk.begin(), chunk.end());
        chunk.erase(std::unique(chunk.begin(), chunk.end()), chunk.end());
        struct Found {
            int priority;
            std::uint32_t dictionary;
            std::size_t key;
            std::uint32_t item;
        };
        std::vector<Found> found;
        for (std::size_t k = 0; k < chunk.size(); ++k) {
            const std::uint64_t hash = Hash(chunk[k]);
            const auto take = [&](std::uint32_t id, std::uint32_t item) {
                const Loaded& loaded = *usable.at(id);
                if (item < loaded.metas.count && loaded.String(loaded.metas[item].expression) == chunk[k]) {
                    found.push_back(Found{loaded.info.priority, id, k, item});
                }
            };
            const bool indexed = use_library_index && metas_index;
            if (indexed) {
                metas_index->PostingsOf(hash, [&](const Posting& posting) {
                    if (usable.contains(posting.dictionary)) {
                        take(posting.dictionary, posting.item);
                    }
                });
            }
            for (const auto& [id, loaded] : usable) {
                if (!indexed || !std::binary_search(covered.begin(), covered.end(), static_cast<std::int64_t>(id))) {
                    loaded->ItemsOf(loaded->meta_keys, hash, [&, id = id](std::uint32_t item) { take(id, item); });
                }
            }
        }
        // ORDER BY priority, id; then as the index gave them (by expression, then row).
        std::sort(found.begin(), found.end(), [](const Found& a, const Found& b) {
            if (a.priority != b.priority) return a.priority < b.priority;
            if (a.dictionary != b.dictionary) return a.dictionary < b.dictionary;
            if (a.key != b.key) return a.key < b.key;
            return a.item < b.item;
        });
        for (const Found& f : found) {
            const Loaded& loaded = *usable.at(f.dictionary);
            const MetaRecord& record = loaded.metas[f.item];
            out.push_back(Meta{loaded.info.title, loaded.info.frequency_mode, std::string(loaded.String(record.expression)),
                               std::string(loaded.String(record.mode)), std::string(loaded.String(record.data))});
        }
    }
    return out;
}

std::vector<Kanji> Library::FindKanji(const std::string& character) {
    std::lock_guard lock(mutex);
    RefreshLocked();
    std::vector<Kanji> out;
    const std::uint64_t hash = Hash(character);
    for (const auto& loaded : dictionaries) {
        if (!loaded->info.enabled || loaded->kanji.count == 0) {
            continue;
        }
        loaded->ItemsOf(loaded->kanji_keys, hash, [&](std::uint32_t item) {
            if (item >= loaded->kanji.count) {
                return;
            }
            const KanjiRecord& record = loaded->kanji[item];
            if (loaded->String(record.character) != character) {
                return;
            }
            out.push_back(Kanji{loaded->info.id, loaded->info.title, loaded->info.priority, character,
                                std::string(loaded->String(record.onyomi)), std::string(loaded->String(record.kunyomi)),
                                std::string(loaded->String(record.tags)), std::string(loaded->String(record.meanings)),
                                std::string(loaded->String(record.stats))});
        });
    }
    return out;
}

std::vector<Meta> Library::FindKanjiMeta(const std::string& character) {
    std::lock_guard lock(mutex);
    RefreshLocked();
    std::vector<Meta> out;
    const std::uint64_t hash = Hash(character);
    for (const auto& loaded : dictionaries) {
        if (!loaded->info.enabled || loaded->kanji_metas.count == 0) {
            continue;
        }
        loaded->ItemsOf(loaded->kanji_meta_keys, hash, [&](std::uint32_t item) {
            if (item >= loaded->kanji_metas.count) {
                return;
            }
            const MetaRecord& record = loaded->kanji_metas[item];
            if (loaded->String(record.expression) == character) {
                out.push_back(Meta{loaded->info.title, loaded->info.frequency_mode, character,
                                   std::string(loaded->String(record.mode)), std::string(loaded->String(record.data))});
            }
        });
    }
    return out;
}

std::optional<std::string> Library::Media(std::int64_t dictionary_id, const std::string& path) {
    std::lock_guard lock(mutex);
    Loaded* loaded = FindLocked(dictionary_id);
    if (loaded == nullptr) {
        RefreshLocked();
        loaded = FindLocked(dictionary_id);
    }
    if (loaded == nullptr || loaded->media.count == 0) {
        return std::nullopt;
    }
    std::uint32_t place = 0;
    for (std::uint32_t left = loaded->media.count; left > 0;) {
        const std::uint32_t half = left / 2;
        if (loaded->String(loaded->media[place + half].path) < std::string_view(path)) {
            place += half + 1;
            left -= half + 1;
        } else {
            left = half;
        }
    }
    const MediaRecord* at = place < loaded->media.count ? &loaded->media[place] : nullptr;
    const std::size_t media_size = loaded->media_bytes.Size();
    if (at == nullptr || loaded->String(at->path) != path ||
        at->offset > media_size || at->size > media_size - at->offset) {
        return std::nullopt;
    }
    return std::string(reinterpret_cast<const char*>(loaded->media_bytes.At(at->offset, at->size)), at->size);
}

std::vector<std::pair<std::string, std::string>> Library::Styles() {
    std::lock_guard lock(mutex);
    RefreshLocked();
    std::vector<std::pair<std::string, std::string>> out;
    for (const auto& loaded : dictionaries) {
        if (loaded->info.enabled && !loaded->info.styles.empty()) {
            out.emplace_back(loaded->info.title, loaded->info.styles);
        }
    }
    return out;
}

std::uint32_t Library::TermCount(std::int64_t dictionary_id) {
    std::lock_guard lock(mutex);
    const Loaded* loaded = FindLocked(dictionary_id);
    return loaded != nullptr ? loaded->entries.count : 0;
}

Term Library::TermAt(std::int64_t dictionary_id, std::uint32_t entry) {
    std::lock_guard lock(mutex);
    const Loaded* loaded = FindLocked(dictionary_id);
    Term term;
    if (loaded == nullptr || entry >= loaded->entries.count) {
        return term;
    }
    const EntryRecord& record = loaded->entries[entry];
    term.dictionary_id = dictionary_id;
    term.entry = entry;
    term.dictionary = loaded->info.title;
    term.priority = loaded->info.priority;
    term.expression = loaded->String(record.expression);
    term.reading = loaded->String(record.reading);
    term.definition_tags = loaded->String(record.definition_tags);
    term.rules = loaded->String(record.rules);
    term.score = record.score;
    term.sequence = record.sequence;
    term.term_tags = loaded->String(record.term_tags);
    term.scoped = !loaded->info.scope.empty();
    return term;
}

std::uint32_t Library::MetaCount(std::int64_t dictionary_id) {
    std::lock_guard lock(mutex);
    const Loaded* loaded = FindLocked(dictionary_id);
    return loaded != nullptr ? loaded->metas.count : 0;
}

Meta Library::MetaAt(std::int64_t dictionary_id, std::uint32_t item) {
    std::lock_guard lock(mutex);
    const Loaded* loaded = FindLocked(dictionary_id);
    if (loaded == nullptr || item >= loaded->metas.count) {
        return {};
    }
    const MetaRecord& record = loaded->metas[item];
    return Meta{loaded->info.title, loaded->info.frequency_mode, std::string(loaded->String(record.expression)),
                std::string(loaded->String(record.mode)), std::string(loaded->String(record.data))};
}

std::vector<std::string> Library::MediaPaths(std::int64_t dictionary_id) {
    std::lock_guard lock(mutex);
    std::vector<std::string> out;
    if (const Loaded* loaded = FindLocked(dictionary_id)) {
        for (std::uint32_t i = 0; i < loaded->media.count; ++i) {
            out.emplace_back(loaded->String(loaded->media[i].path));
        }
    }
    return out;
}

} // namespace Dict
