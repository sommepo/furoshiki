// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace ReaderLookup {

/// One short word of a line, as a grammar of Japanese divides it: 食べられた is 食べ, られ and た.
struct Token {
    /// Its place in the line, in UTF-16 units; a line break inside the word counts.
    int first{};
    int length{};
    /// Whether the model has the word; characters that it has no word for are guessed at.
    bool known{};
    std::u16string shown;   // as in the line, without line breaks
    std::u16string base;    // the dictionary form, spelled as in the line
    std::u16string lemma;   // for a word shown in kana whose usual spelling is another: that spelling
    std::u16string reading; // the dictionary form's reading in hiragana, for a word shown with kanji
};

/// Divides a line into short words with the words and the grammar of UniDic, in the compact form that
/// tools/word-model.py makes. It knows which words follow which, so いた after 住んで is いる, not 板.
class Tokenizer {
public:
    /// `data` is words.bin, 8-byte aligned; it is not copied and must outlive the tokenizer.
    /// Null when it is no model.
    static std::unique_ptr<Tokenizer> Open(const void* data, std::size_t size);
    /// The model that is part of this library; null in a build that does not have it.
    static const Tokenizer* BuiltIn();
    ~Tokenizer();

    /// The likeliest words of `text`, in order and without spaces. Line breaks are passed over, since a text
    /// box breaks a line inside a word. Safe from several threads.
    [[nodiscard]] std::vector<Token> Read(std::u16string_view text) const;

private:
    struct Model;
    explicit Tokenizer(std::unique_ptr<Model> model);
    std::unique_ptr<Model> model;
};

} // namespace ReaderLookup
