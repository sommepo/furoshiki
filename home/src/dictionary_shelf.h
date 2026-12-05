// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <memory>
#include <QList>
#include <QString>
#include <QStringList>

namespace Home {

/// One installed dictionary as the Dictionaries page shows it.
struct DictionaryEntry {
    qint64 id{};
    QString title;
    QString revision;
    QString author;
    QString description;
    QString frequency_mode; ///< Its index.json's frequencyMode, where it has one
    qint64 terms{};
    qint64 metas{};  ///< Frequency and pitch entries
    qint64 media{};  ///< Pictures its entries show
    bool enabled{};
    bool names{}; ///< A game's names dictionary, which Furoshiki installs and keeps up to date itself
    qint64 kanji{}; ///< Characters of its kanji banks
    /// Which of the popup's tabs its entries are in ("word", "grammar", "kanji", "name"): the
    /// user's choice, else what its title says (PopupModel::KindOfTitle), else words. Empty from
    /// a shelf that does not say.
    QString kind;
    QString kind_auto;  ///< What it is without a choice of the user's
    bool kind_chosen{}; ///< The user chose `kind`
    /// In the popup: "open" (always expanded), "folded" (always collapsed), or empty (as the
    /// popup's own setting has it).
    QString fold;
    /// The user's own name for it in the popup, and their CSS for its meanings; empty: none.
    QString own_name;
    QString own_css;
    /// What it is on Anki cards: "monolingual", "bilingual" (the card markers of those names
    /// take the first such dictionary), "exclude" (on no card), or empty. The user's choice, else
    /// what its title says (CardBuilder::CategoryOf).
    QString category;
    QString category_auto;  ///< What it is without a choice of the user's
    bool category_chosen{}; ///< The user chose `category`
    QString marker;         ///< Its own card marker ("single-glossary-..."), where it has definitions
};

/// A pending dictionary update found by CheckUpdates, shown before installing.
struct DictionaryUpdate {
    QString title;
    QString revision;
    QString new_revision;
};

/// What the page says while it works: an import, a download or a deletion.
struct DictionaryWork {
    bool busy{};
    QString doing;  ///< "Importing 大辞泉", "Downloading Jitendex"
    int done{};     ///< Banks done (or megabytes downloaded)
    int total{};    ///< Of all; 0 while not known
    QString unit;   ///< "" for banks, "MB" for a download
    int file{};     ///< Which file of the import, from 1
    int files{};    ///< How many files the import has
    bool checking{}; ///< Asking the dictionaries' addresses for newer revisions
    bool updating{}; ///< Installing newer revisions: `file` of `files` dictionaries
};

/// The old dictionary file's dictionaries moved into the dictionary engine (once, at the first
/// start with the engine): how far it is.
struct DictionaryConversion {
    int done{};
    int total{};
    QString title; ///< The one being moved
    int step{};    ///< Its parts done (banks and pictures) of `steps`
    int steps{};
    bool finished{};    ///< Over (DictionaryDatabase::Conversion)
    QStringList failed; ///< When over: what did not come whole
    double seconds{};
    int resumed{}; ///< Moved by an earlier start closed halfway
};

/**
 * The Dictionaries page's work (Settings › Dictionaries): the installed dictionaries in their
 * lookup order, and what can be done to them, one or many at once. The page
 * (dictionary_panel.*) asks and draws; this does the work, on a thread of its own where it takes
 * long, and says `changed` when anything the page shows is different. Made where the reader is
 * built in (dictionary_shelf.cpp); without it the page is not there.
 */
class DictionaryShelf {
public:
    virtual ~DictionaryShelf() = default;

    /// The dictionaries, in their lookup order; kept, and read again after each change.
    [[nodiscard]] virtual QList<DictionaryEntry> List() = 0;
    /// Reads the list again at the next List() (the names dictionaries a game installed).
    virtual void Refresh() = 0;
    [[nodiscard]] virtual DictionaryWork Work() const = 0;
    /// The old dictionary file's dictionaries are still being moved into the dictionary engine:
    /// until then the list is the old file's.
    [[nodiscard]] virtual bool Converting() const = 0;
    [[nodiscard]] virtual DictionaryConversion Conversion() const = 0;
    /// The move given up for imports from the dictionaries' own files: what it had moved taken
    /// out and the old file deleted (DictionaryDatabase::AbandonConversion). How many it had.
    virtual int AbandonConversion() = 0;
    /// What went wrong in the last import, one line a file; empty when nothing did.
    [[nodiscard]] virtual QStringList Problems() const = 0;
    /// The last import in a line ("Imported 58 · 12 already installed · 1 problem"), until the
    /// next or until it is put away (ClearProblems); empty when there is none.
    [[nodiscard]] virtual QString LastImport() const = 0;
    virtual void ClearProblems() = 0;

    virtual void SetEnabled(const QList<qint64>& ids, bool on) = 0;
    /// The dictionaries that are not names dictionaries, in their new order: the names
    /// dictionaries keep their places among them.
    virtual void Reorder(const QList<qint64>& order) = 0;
    virtual void Delete(const QList<qint64>& ids) = 0;
    /// The popup's tab for those dictionaries' entries ("word", "grammar", "kanji", "name"), or
    /// with an empty kind as their titles say again.
    virtual void SetKind(const QList<qint64>&, const QString&) {}
    /// Whether those dictionaries are always expanded ("open") or always collapsed ("folded") in
    /// the popup, or with an empty word as the popup's own setting has it.
    virtual void SetFold(const QList<qint64>&, const QString&) {}
    /// One dictionary's own name in the popup, and its own CSS for its meanings (nothing: none).
    virtual void SetOwnName(qint64, const QString&) {}
    virtual void SetOwnCss(qint64, const QString&) {}
    /// What those dictionaries are on Anki cards ("monolingual", "bilingual", "exclude", "none"),
    /// or with an empty category as their titles say again.
    virtual void SetCategory(const QList<qint64>&, const QString&) {}
    /// Whether an Anki field takes {monolingual-definition} or {bilingual-definition}: the page
    /// shows what each dictionary is on cards only to a user who uses that.
    [[nodiscard]] virtual bool CategoriesInFields() const { return false; }
    /// Files (.zip) and folders: a folder is every .zip in it and in its folders, at any depth.
    /// A .zip that is no dictionary is passed by without a word.
    virtual void Import(const QStringList& paths) = 0;
    /// The recommended dictionaries (Jitendex for words, KANJIDIC for kanji) that are not
    /// installed, by name; empty when both are.
    [[nodiscard]] virtual QStringList RecommendedMissing() = 0;
    /// Fetches and installs those, one after the other; said when done or when it could not.
    virtual void DownloadRecommended() = 0;
    /// Whether any installed dictionary says where its newer revisions are (a Yomitan
    /// dictionary's isUpdatable, indexUrl and downloadUrl): the page offers the check only then.
    [[nodiscard]] virtual bool Updatable() { return false; }
    /// Asks each such dictionary's address what its revision is now; says what it found.
    virtual void CheckUpdates() {}
    /// The titles the last check found a newer revision of, until they are installed.
    [[nodiscard]] virtual QStringList UpdatesFound() const { return {}; }
    /// The pending updates with their current and new revisions, for preview before updating.
    [[nodiscard]] virtual QList<DictionaryUpdate> PendingUpdates() const { return {}; }
    /// Downloads those and puts each in the old one's place: the same place in the lookup
    /// order, on or off as it was, with the name, CSS, type and card category the user gave it.
    /// The old one is taken out only once the download is a whole dictionary of another revision.
    virtual void ApplyUpdates() {}
    /// Stops the import or download in progress; what was imported before it stays.
    virtual void Cancel() = 0;
    /// The page's Faster imports: a few files imported at a time where memory is free for it.
    [[nodiscard]] virtual bool FasterImports() const { return true; }
    virtual void SetFasterImports(bool) {}
    /// Whether the page shows what each dictionary is on Anki cards (its CARDS column and
    /// filters): the user's switch. Until they touch it, on for a user who already uses that.
    [[nodiscard]] virtual bool ShowCategories() const { return false; }
    virtual void SetShowCategories(bool) {}

    /// Said on the window's thread whenever the list, the work or the problems change.
    std::function<void()> changed;
    /// A short line for the page's foot ("Imported 3 dictionaries").
    std::function<void(const QString&)> say;
};

/// The reader's dictionaries (ReaderSession's database); null where the reader is not built in.
std::unique_ptr<DictionaryShelf> MakeReaderDictionaryShelf();

} // namespace Home
