// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <functional>
#include <optional>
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
    QString meta_mode; ///< What most of those rows are: "freq", "pitch"; empty where unknown
    qint64 media{};  ///< Pictures its entries show
    bool enabled{};
    bool names{}; ///< A game's names dictionary, which Furoshiki installs and keeps up to date itself
    qint64 kanji{}; ///< Characters of its kanji banks
    /// Popup tab category ("word", "grammar", "kanji", "name"): explicit override if set,
    /// otherwise inferred from the title (PopupModel::KindOfTitle), defaulting to "word".
    QString kind;
    QString kind_auto;  ///< Automatically inferred popup tab kind
    bool kind_chosen{}; ///< True when `kind` is an explicit override
    /// Popup expansion override: "open" (always expanded), "folded" (always collapsed), or empty
    /// to follow the global popup setting.
    QString fold;
    /// Custom display name in the popup and custom CSS for its definitions; empty if unset.
    QString own_name;
    QString own_css;
    /// Anki card category: "monolingual", "bilingual" (matched by corresponding card markers),
    /// "exclude" (omitted from cards), or empty. Uses explicit override or CardBuilder::CategoryOf.
    QString category;
    QString category_auto;  ///< Automatically inferred Anki card category
    bool category_chosen{}; ///< True when `category` is an explicit override
    QString marker;         ///< Its own card marker ("single-glossary-..."), where it has definitions
};

/// A pending dictionary update found by CheckUpdates, shown before installing.
struct DictionaryUpdate {
    QString title;
    QString revision;
    QString new_revision;
};

/// A dictionary offered for download: its name, what it adds ("Words"), the download's size, and
/// whether it is chosen at first (not where an installed one does its work already).
struct RecommendedEntry {
    QString name;
    QString gives;
    int megabytes{};
    bool chosen{};
};

/// A file about to be imported that is another edition of an installed dictionary.
struct DictionaryReplace {
    QString file;
    qint64 id{};    ///< The installed one's
    QString title, revision;         ///< The installed one's
    QString new_title, new_revision; ///< The file's
    bool older{};   ///< The file is the earlier of the two
};
/// The answer: the ids of the dictionaries to replace, whose files take their places, names and
/// categories (each old one stays until its new one is ready). Of the files left over, one of an
/// installed title is left out and another edition is imported beside. No list at all: every file
/// that was asked about is left out.
using ReplaceAnswer = std::function<void(const std::optional<QList<qint64>>& ids)>;

/// What the page says while it works: an import, a download or a deletion.
struct DictionaryWork {
    bool busy{};
    QString doing;  ///< "Importing 大辞泉", "Downloading JMdict"
    int done{};     ///< Banks done (or megabytes downloaded)
    int total{};    ///< Of all; 0 while not known
    QString unit;   ///< "" for banks, "MB" for a download
    int file{};     ///< Which file of the import, from 1
    int files{};    ///< How many files the import has
    bool checking{}; ///< Asking the dictionaries' addresses for newer revisions
    bool updating{}; ///< Installing newer revisions: `file` of `files` dictionaries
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
    /// What went wrong in the last import, one line a file; empty when nothing did.
    [[nodiscard]] virtual QStringList Problems() const = 0;
    /// The last import in a line ("Imported 58 · 12 already installed · 1 error"), until the
    /// next or until its problems are put away (ClearProblems); empty when there is none.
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
    /// Returns true if any Anki field uses {monolingual-definition} or {bilingual-definition},
    /// enabling default visibility of card category columns.
    [[nodiscard]] virtual bool CategoriesInFields() const { return false; }
    /// Files (.zip) and folders: a folder is every .zip in it and in its folders, at any depth.
    /// A .zip that is no dictionary is passed by without a word.
    virtual void Import(const QStringList& paths) = 0;
    /// The recommended dictionaries (words, kanji, word frequency) that are not installed.
    [[nodiscard]] virtual QList<RecommendedEntry> Recommended() = 0;
    /// Fetches and installs those of these names, one after the other; said when done or when it
    /// could not. Without names: the ones chosen at first.
    virtual void DownloadRecommended(const QStringList& names) = 0;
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
    /// Downloads pending updates and replaces each dictionary in place, preserving lookup order,
    /// enabled state, custom name, CSS, type, and card category. The previous revision is removed
    /// only after the new revision downloads and imports cleanly.
    virtual void ApplyUpdates() {}
    /// Stops the import or download in progress; what was imported before it stays.
    virtual void Cancel() = 0;
    /// The page's Faster imports: a few files imported at a time where memory is free for it.
    [[nodiscard]] virtual bool FasterImports() const { return true; }
    virtual void SetFasterImports(bool) {}
    /// Whether the page shows the advanced Anki card category and fold columns/filters. Defaults
    /// to enabled when Anki field templates already reference category markers.
    [[nodiscard]] virtual bool ShowCategories() const { return false; }
    virtual void SetShowCategories(bool) {}

    /// Said on the window's thread whenever the list, the work or the problems change.
    std::function<void()> changed;
    /// Asks which installed dictionaries the files replace, before anything is imported. Unset:
    /// nothing is replaced, a file of an installed title is left out and another edition is
    /// imported beside.
    std::function<void(const QList<DictionaryReplace>& found, ReplaceAnswer take)> ask_replace;
    /// A short line for the page's foot ("Imported 3 dictionaries").
    std::function<void(const QString&)> say;
};

/// The reader's dictionaries (ReaderSession's database); null where the reader is not built in.
std::unique_ptr<DictionaryShelf> MakeReaderDictionaryShelf();

} // namespace Home
