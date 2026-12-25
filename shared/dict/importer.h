// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include "dict/library.h"

namespace Dict::Detail {

/// What an import wrote, for the library to take in.
struct Written {
    bool ok = false;
    bool already_there = false;
    bool not_dictionary = false;
    std::string error;
    std::string title;
    std::string revision;
    std::string author;
    /// Where a newer revision is asked for and fetched (its index.json's indexUrl and
    /// downloadUrl), for a dictionary that says it can be updated (isUpdatable); else empty.
    std::string index_url;
    std::string download_url;
    std::string description;
    std::string frequency_mode;
    std::string scope;
    std::string styles;
    std::int64_t terms = 0;
    std::int64_t metas = 0;
    std::int64_t media = 0;
    std::int64_t kanji = 0;
};

/// Imports the dictionary at `zip_path` into the (new) folder `out_folder`. `title_taken`
/// says whether a dictionary of that title is in the library already.
Written WriteDictionary(const std::string& zip_path, const std::string& out_folder, const ImportOptions& options,
                        const std::function<bool(const std::string&)>& title_taken);
/// The same from any source.
Written WriteDictionaryFrom(Source& source, const std::string& out_folder, const ImportOptions& options,
                            const std::function<bool(const std::string&)>& title_taken);

/**
 * The same import in steps, where nothing can wait for a thread (WebAssembly in a browser). One
 * writes: Open, Train, Write, then Add for each job in order, and Finish. Others open the same file,
 * Train it or are given what was trained, and Prepare jobs for it.
 */
class Steps {
public:
    Steps();
    ~Steps();

    /// False when the import ends here; Finish says why.
    bool Open(const std::string& zip_path, const std::function<bool(const std::string&)>& title_taken);
    /// Makes Trained from a sample of the file, where it was not set.
    bool Train();
    /// Starts writing, with what was trained.
    bool Write(const std::string& out_folder);
    /// How many bytes each job reads.
    [[nodiscard]] std::vector<std::uint64_t> Jobs() const;
    [[nodiscard]] const std::string& Trained() const;
    void SetTrained(std::string trained);
    /// A job's records as bytes for Add; empty when it failed.
    std::string Prepare(std::size_t job);
    bool Add(std::string_view prepared);
    Written Finish();

private:
    struct State;
    std::unique_ptr<State> state;
};

/// The info.json of a dictionary written.
std::string InfoJson(const Written& written, std::int64_t id);

} // namespace Dict::Detail
