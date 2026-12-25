// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// Furoshiki's dictionary engine: Yomitan dictionaries imported into
// files of its own, a folder each, and looked up through one index of the whole library.
// Plain C++ (no Qt), for the desktop, Android (through JNI) and the PS Vita alike. Every text
// is UTF-8.

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace Dict {

namespace Detail {
class Steps;
struct Written;
}

struct DictionaryInfo {
    std::int64_t id = 0;
    std::string folder;
    std::string title;
    std::string revision;
    std::string author;
    /// Where a newer revision is asked for and fetched; empty for a dictionary that cannot be updated.
    std::string index_url;
    std::string download_url;
    std::string description;
    std::string frequency_mode;
    /// "|ID|ID|" (Furoshiki's game IDs, upper case) for a names dictionary, "" for every game.
    std::string scope;
    std::string styles; ///< its styles.css
    int priority = 0;   ///< its place in the library's order, from 0
    bool enabled = true;
    std::int64_t terms = 0;
    std::int64_t metas = 0;
    std::int64_t media = 0;
    std::int64_t kanji = 0; ///< characters of a kanji bank
    /// The mode most of its meta rows have ("freq", "pitch", "ipa"...), from a sample of them when
    /// it is opened; empty for a dictionary without any. Yomitan's index says no kind, its rows do.
    std::string meta_mode;
};

struct ImportOptions {
    /// Threads that read, parse and compress (besides the one that writes); 0: the machine's.
    int threads = 0;
    /// Bank text read ahead of the writer at most, in bytes.
    std::int64_t ahead_bytes = 128ll * 1024 * 1024;
    std::function<void(int done, int total)> progress;
    /// Asked between banks; false cancels the import.
    std::function<bool()> keep_going;
    /// Called once the dictionary's files are written, before it joins the library: imports that
    /// run side by side wait here for the ones before them, so that the library keeps their order.
    std::function<void()> before_join;
    /// When positive, replaces that installed dictionary: its title may match the replaced one,
    /// and only once the new revision is written and opened does it take the old one's place and
    /// enabled state and remove the old files.
    std::int64_t replace_id = 0;
    /// Replaces the installed dictionary of the same title, as replace_id does. Without one it is
    /// an ordinary import.
    bool replace_same_title = false;
};

struct ImportResult {
    bool ok = false;
    bool already_there = false;
    bool not_dictionary = false; ///< the zip has no index.json
    /// Already there, and the installed one had no update addresses: it has the file's now (a
    /// dictionary imported before they were kept, imported again to be checked for updates).
    bool update_address_added = false;
    /// Already there: the installed dictionary of this title, and whether the file is another
    /// revision of it (nothing says which of the two is later).
    std::int64_t same_title_id = 0;
    bool newer = false;
    /// Imported beside another edition of the same dictionary, one whose title differs in its date
    /// alone (Library::TakePlace puts the new one in its place); 0: there is none.
    std::int64_t older_edition_id = 0;
    std::string error;
    std::string title;
    std::int64_t id = 0;
    std::int64_t terms = 0;
    std::int64_t metas = 0;
    std::int64_t media = 0;
    std::int64_t kanji = 0;
};

/// A term found, without its definition (Library::Definition reads that).
struct Term {
    std::int64_t dictionary_id = 0;
    std::uint32_t entry = 0;
    std::string dictionary;
    int priority = 0;
    std::string expression;
    std::string reading; ///< "" when it is the expression
    std::string definition_tags;
    std::string rules;
    int score = 0;
    std::int64_t sequence = 0;
    std::string term_tags;
    bool scoped = false; ///< from a dictionary for the running game only
};

/// A character of a kanji dictionary.
struct Kanji {
    std::int64_t dictionary_id = 0;
    std::string dictionary;
    int priority = 0;
    std::string character;
    std::string onyomi;   ///< space-separated, as the bank has them
    std::string kunyomi;
    std::string tags;
    std::string meanings; ///< a JSON array
    std::string stats;    ///< a JSON object
};

struct Meta {
    std::string dictionary;
    std::string frequency_mode;
    std::string expression;
    std::string mode;
    std::string data; ///< its value as JSON
};

/**
 * Where an import takes a dictionary from: a Yomitan zip (Library::Import makes one), or
 * anything else that can give its index, banks and pictures. Read is called from several
 * threads at once.
 */
class Source {
public:
    virtual ~Source() = default;
    /// index.json's text.
    virtual std::string Index() = 0;
    /// The banks' names, in their order.
    virtual std::vector<std::string> TermBanks() = 0;
    virtual std::vector<std::string> MetaBanks() = 0;
    /// A kanji dictionary's banks (none, unless the source has them).
    virtual std::vector<std::string> KanjiBanks() {
        return {};
    }
    virtual std::vector<std::string> KanjiMetaBanks() {
        return {};
    }
    /// The pictures' names, and the path glossaries name each by.
    virtual std::vector<std::string> Media() = 0;
    virtual std::string MediaPath(const std::string& name) = 0;
    /// About how big a bank or picture is (its text, unpacked), to bound what is read ahead.
    virtual std::uint64_t Size(const std::string& name) = 0;
    /// A bank's JSON (an array of rows, as Yomitan writes them) or a picture's bytes. Throws
    /// std::runtime_error when it cannot.
    virtual std::string Read(const std::string& name) = 0;
    /// `names` are read next, in this order: a source that is slow to ask may fetch them together.
    /// An empty list ends that.
    virtual void Ahead(const std::vector<std::string>& /*names*/) {}
    /// The dictionary's styles.css, or "".
    virtual std::string Styles() = 0;
};

/// A dictionary's title without the date of its edition at the end, if it has one:
/// "Jitendex.org [2026-11-23]", "JMdict 20261123" and "JMdict (2026.11.23)" lose theirs.
[[nodiscard]] std::string TitleWithoutDate(std::string_view title);

class Library {
public:
    /// Opens (and makes) the library in `folder`. A half-written import and the folder of a
    /// dictionary whose removal library.json records are removed. No other folder is: when
    /// library.json is missing or cannot be read, the dictionary folders found are listed again.
    explicit Library(std::string folder);
    ~Library();
    Library(const Library&) = delete;
    Library& operator=(const Library&) = delete;

    [[nodiscard]] const std::string& Folder() const {
        return folder;
    }

    /// The dictionaries in their order.
    [[nodiscard]] std::vector<DictionaryInfo> Dictionaries();
    [[nodiscard]] bool HasEnabled();
    /// Each change below returns false when library.json could not be saved. The library is
    /// then as it was last saved, in memory and on disk, and no folder has been removed.
    bool SetEnabled(std::int64_t id, bool enabled);
    /// Puts the dictionaries in this order (ids it does not name keep theirs, after these).
    bool SetOrder(const std::vector<std::int64_t>& ids);
    /// Puts the dictionary `id` where `old_id` is, with its enabled state, and removes `old_id`.
    bool TakePlace(std::int64_t id, std::int64_t old_id);
    bool Delete(std::int64_t id);
    /// Many at once: one save of the library, each removed dictionary's folder gone.
    bool SetEnabled(const std::vector<std::int64_t>& ids, bool enabled);
    bool Delete(const std::vector<std::int64_t>& ids);

    /// Imports a Yomitan dictionary (.zip). It is written to a folder of its own beside the
    /// others and only joins the library once whole.
    ImportResult Import(const std::string& zip_path, const ImportOptions& options = {});
    /// The same from any source (another store's rows).
    ImportResult ImportFrom(Source& source, const ImportOptions& options = {});
    /// An import whose parts are prepared elsewhere (Detail::Steps): starts writing it, and joins
    /// it to the library once every part was added. False: EndImport says why it can't be.
    bool BeginImport(Detail::Steps& steps, const std::string& zip_path, std::int64_t replace_id = 0);
    ImportResult EndImport(Detail::Steps& steps);
    /// Removes what an import left that was begun and not ended.
    void DropImport();

    /**
     * Terms of enabled dictionaries whose expression or reading is one of `keys`: of the
     * dictionaries for every game, and of those scoped to `game` (a game ID) when one is
     * given. In the order SQLite gave them (each key in byte order, by expression then by
     * reading; within a key, by dictionary and entry), so that ranking stays as it was.
     */
    /// Whether a key is nothing but long-vowel marks, dots and dashes: no reading (FindTerms).
    [[nodiscard]] static bool FillerReading(std::string_view key);
    [[nodiscard]] std::vector<Term> FindTerms(const std::vector<std::string>& keys, const std::string& game = {});
    /// The definition (glossary JSON) of a term FindTerms gave.
    [[nodiscard]] std::string Definition(std::int64_t dictionary_id, std::uint32_t entry);
    /// Frequency, pitch and other meta rows of enabled dictionaries for these expressions.
    [[nodiscard]] std::vector<Meta> FindMeta(const std::vector<std::string>& expressions);
    /// A character in the enabled kanji dictionaries, in their order.
    [[nodiscard]] std::vector<Kanji> FindKanji(const std::string& character);
    /// Frequencies of a character (kanji_meta_bank) in the enabled dictionaries, in their order.
    [[nodiscard]] std::vector<Meta> FindKanjiMeta(const std::string& character);
    /// A picture of a dictionary by its path in the zip.
    [[nodiscard]] std::optional<std::string> Media(std::int64_t dictionary_id, const std::string& path);
    /// (title, styles.css) of the enabled dictionaries that have a stylesheet.
    [[nodiscard]] std::vector<std::pair<std::string, std::string>> Styles();

    /// Every term, meta and picture of a dictionary in the order imported (for checks and for
    /// moving a library elsewhere).
    [[nodiscard]] std::uint32_t TermCount(std::int64_t dictionary_id);
    [[nodiscard]] Term TermAt(std::int64_t dictionary_id, std::uint32_t entry);
    [[nodiscard]] std::uint32_t MetaCount(std::int64_t dictionary_id);
    [[nodiscard]] Meta MetaAt(std::int64_t dictionary_id, std::uint32_t item);
    [[nodiscard]] std::vector<std::string> MediaPaths(std::int64_t dictionary_id);

    /**
     * Rebuilds the library's index of every dictionary's keys. An import or a removal does not:
     * a dictionary the index does not cover is asked on its own (and one removed is passed
     * by), which is a little slower. Called once a batch of imports is over.
     */
    void Compact();
    /// How many dictionaries the index does not cover.
    [[nodiscard]] int Uncovered();

    /// For the benches: look keys up in every dictionary's own keys.bin instead of the
    /// library's index.
    void UseLibraryIndex(bool use);

private:
    struct Loaded;
    struct Index;

    std::string importing; ///< the folder of the import begun
    std::int64_t replacing = 0; ///< the dictionary that it takes the place of, or 0
    bool Taken(const std::string& title, std::int64_t replace_id);
    void NoteSameTitleLocked(const Detail::Written& written, ImportResult& result) const;
    /// Joins what was written into the folder `work` to the library, or removes it.
    ImportResult Join(const Detail::Written& written, const std::string& work, const ImportOptions& options);
    ImportResult ImportWith(const ImportOptions& options,
                            const std::function<Detail::Written(const std::string&, const ImportOptions&,
                                                                const std::function<bool(const std::string&)>&)>& write);
    void LoadLocked(bool have_lock = false);
    /// Loads the library again when another process changed it (Android's app and its game
    /// process share one); a few microseconds when nothing changed.
    void RefreshLocked(bool have_lock = false);
    /// The installed dictionary of `title` given update addresses where it has none (info.json
    /// and the loaded record); true when one was.
    bool AddUpdateAddressesLocked(const std::string& title, const std::string& index_url, const std::string& download_url);
    /// Removes what an import that did not finish left (its work folder, unless it may still be
    /// going on in another process) and the folders library.json records as being removed.
    void RemoveLeftoversLocked();
    /// Lists the dictionary folders on disk again, for a library.json that is missing or unreadable.
    void AdoptFoldersLocked();
    /// Removes `folders` from disk after a save that no longer lists them.
    void RemoveFoldersLocked(const std::vector<std::string>& folders);
    bool SaveLocked();
    void OpenIndexLocked();
    void BuildIndexLocked();
    [[nodiscard]] Loaded* FindLocked(std::int64_t id);

    std::string folder;
    std::mutex mutex;
    std::vector<std::unique_ptr<Loaded>> dictionaries; // in their order
    /// A dictionary library.json lists whose files could not be opened. It is written back at
    /// its place in every save, so that it returns once its files can be read again.
    struct Unopened {
        std::size_t position = 0;
        std::int64_t id = 0;
        std::string folder;
        bool enabled = true;
        std::string title;
    };
    std::vector<Unopened> unopened;
    std::set<std::string> listed_folders; // all folder names present in library.json
    /// Folders of removed dictionaries. library.json records them ("removing") in the save that
    /// stops listing them, so that an opening after a crash can finish the removal.
    std::set<std::string> removing;
    /// library.json exists but could not be read as a library: a copy is kept before it is replaced.
    bool manifest_damaged = false;
    std::int64_t next_id = 1;
    std::unique_ptr<Index> terms_index;
    std::unique_ptr<Index> metas_index;
    std::vector<std::int64_t> covered; // the dictionaries the index was made of, sorted
    bool use_library_index = true;
    std::string seen_state; // library.json and index.stamp as last read (StateOf)
};

/// A dictionary's scope as kept: "|ID|ID|" from its games, "" for every game.
std::string ScopeText(const std::vector<std::string>& games);

} // namespace Dict
