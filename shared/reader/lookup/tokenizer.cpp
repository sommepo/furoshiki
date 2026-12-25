// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later
#include "reader/lookup/tokenizer.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <limits>
#include <span>

// words.bin, in little endian, each section aligned to 8 bytes:
//   a head (Open below), then the place and size of each section
//   after, before   the grammar: `rank` numbers for each of the numbers that a word has towards the next word
//                   and the previous one. What it costs that one word follows another is the product.
//   units           the spellings, sorted by their UTF-16 units, one after the other
//   lengths, counts of each spelling: its units and its entries
//   blocks          where the spelling of each 64th begins in units and its entries in the columns
//   left, right, cost, word   the entries: their numbers in the grammar, their own cost, their word
//   forms           the words: the places in pool of its dictionary form, kanji spelling and reading
//   pool            texts, each after its length
//   ranges          classes of characters, from the first character of each range
//   unknown         the entries for characters that no spelling covers, by class

namespace ReaderLookup {

namespace {

constexpr int Block = 64;
constexpr int LongestGuess = 24; // units taken together as one unknown word

// The magic, nine counts and the two numbers that turn a product into a cost.
constexpr std::size_t HeadSize = 8 + 9 * 4 + 2 * 8;

/// A class of characters, packed as MeCab does it.
struct CharClass {
    std::uint32_t bits;
    [[nodiscard]] std::uint32_t Kinds() const { return bits & 0x3FFFF; }
    [[nodiscard]] int Index() const { return static_cast<int>(bits >> 18 & 0xFF); }
    [[nodiscard]] int Length() const { return static_cast<int>(bits >> 26 & 0xF); }
    [[nodiscard]] bool Group() const { return (bits >> 30 & 1) != 0; }
    [[nodiscard]] bool Always() const { return (bits >> 31) != 0; }
};
constexpr std::uint32_t SpaceKind = 1U << 1;

struct Range {
    std::uint32_t first, bits;
};
struct Unknown {
    std::int32_t index, left, right, cost;
};

} // namespace

struct Tokenizer::Model {
    int rank{};
    std::int32_t spellings{};
    float scale{};
    float mean{};
    std::span<const std::int16_t> after, before;
    std::span<const char16_t> units;
    std::span<const std::uint8_t> lengths, counts;
    std::span<const std::uint32_t> blocks;
    std::span<const std::uint16_t> left, right;
    std::span<const std::int16_t> cost;
    std::span<const std::uint32_t> word;
    std::span<const std::uint32_t> forms;
    std::span<const char16_t> pool;
    std::span<const Range> ranges;
    std::span<const Unknown> unknown;

    struct Spelling {
        std::u16string_view text;
        std::uint32_t entry;
        int count;
    };

    [[nodiscard]] Spelling At(std::int32_t index) const {
        const std::int32_t block = index / Block;
        std::uint32_t unit = blocks[static_cast<std::size_t>(block) * 2];
        std::uint32_t entry = blocks[static_cast<std::size_t>(block) * 2 + 1];
        for (std::int32_t i = block * Block; i < index; ++i) {
            unit += lengths[static_cast<std::size_t>(i)];
            entry += counts[static_cast<std::size_t>(i)];
        }
        const std::size_t at = static_cast<std::size_t>(index);
        return {{units.data() + unit, lengths[at]}, entry, counts[at]};
    }

    [[nodiscard]] CharClass ClassOf(char16_t unit) const {
        const auto it = std::upper_bound(ranges.begin(), ranges.end(), static_cast<std::uint32_t>(unit),
                                         [](std::uint32_t value, const Range& range) { return value < range.first; });
        return {it == ranges.begin() ? 0U : std::prev(it)->bits};
    }

    [[nodiscard]] float Between(std::uint32_t right_of_first, std::uint32_t left_of_second) const {
        const std::int16_t* a = after.data() + static_cast<std::size_t>(left_of_second) * static_cast<std::size_t>(rank);
        const std::int16_t* b = before.data() + static_cast<std::size_t>(right_of_first) * static_cast<std::size_t>(rank);
        std::int32_t sum = 0;
        for (int i = 0; i < rank; ++i) {
            sum += static_cast<std::int32_t>(a[i]) * b[i];
        }
        return static_cast<float>(sum) * scale + mean;
    }

    [[nodiscard]] std::u16string_view Text(std::uint32_t at) const {
        return at == 0 ? std::u16string_view{} : std::u16string_view{pool.data() + at + 1, pool[at]};
    }

    /// Calls `found` with every spelling that `text` begins with, the shortest first.
    template <class Found>
    void Prefixes(std::u16string_view text, const Found& found) const {
        std::int32_t low = 0;
        std::int32_t high = spellings;
        for (std::size_t length = 1; length <= text.size() && low < high; ++length) {
            const std::u16string_view prefix = text.substr(0, length);
            // The spellings from `low` to `high` begin with the prefix one shorter.
            std::int32_t from = low;
            for (std::int32_t to = high; from < to;) {
                const std::int32_t middle = from + (to - from) / 2;
                if (At(middle).text.substr(0, length) < prefix) {
                    from = middle + 1;
                } else {
                    to = middle;
                }
            }
            low = from;
            for (std::int32_t to = high; from < to;) {
                const std::int32_t middle = from + (to - from) / 2;
                if (At(middle).text.substr(0, length) <= prefix) {
                    from = middle + 1;
                } else {
                    to = middle;
                }
            }
            high = from;
            if (low < high) {
                if (const Spelling spelling = At(low); spelling.text.size() == length) {
                    found(spelling);
                }
            }
        }
    }
};

Tokenizer::Tokenizer(std::unique_ptr<Model> model_) : model{std::move(model_)} {}
Tokenizer::~Tokenizer() = default;

std::unique_ptr<Tokenizer> Tokenizer::Open(const void* data, std::size_t size) {
    constexpr std::size_t Sections = 14;
    const auto* bytes = static_cast<const std::uint8_t*>(data);
    if (data == nullptr || size < HeadSize + Sections * 8 || reinterpret_cast<std::uintptr_t>(data) % 8 != 0 ||
        std::memcmp(bytes, "FWORDS1", 8) != 0) {
        return nullptr;
    }
    std::array<std::uint32_t, 9> head{};
    std::memcpy(head.data(), bytes + 8, sizeof(head));
    std::array<double, 2> numbers{};
    std::memcpy(numbers.data(), bytes + 8 + sizeof(head), sizeof(numbers));
    std::array<std::uint32_t, Sections * 2> places{};
    std::memcpy(places.data(), bytes + HeadSize, sizeof(places));

    auto model = std::make_unique<Model>();
    bool good = true;
    std::size_t section = 0;
    const auto take = [&]<class T>(std::span<const T>& into, std::size_t count) {
        const std::size_t at = places[section * 2];
        const std::size_t length = places[section * 2 + 1];
        ++section;
        if (at % 8 != 0 || at > size || length > size - at || length != count * sizeof(T)) {
            good = false;
            return;
        }
        into = {reinterpret_cast<const T*>(bytes + at), count};
    };
    const auto [rank, rights, lefts, spellings, entries, words, pool, ranges, unknown] = head;
    if (rank == 0 || rank > 512 || spellings == 0) {
        return nullptr;
    }
    model->rank = static_cast<int>(rank);
    model->spellings = static_cast<std::int32_t>(spellings);
    model->scale = static_cast<float>(numbers[0]);
    model->mean = static_cast<float>(numbers[1]);
    take(model->after, std::size_t{rights} * rank);
    take(model->before, std::size_t{lefts} * rank);
    take(model->units, places[section * 2 + 1] / sizeof(char16_t));
    take(model->lengths, spellings);
    take(model->counts, spellings);
    take(model->blocks, (std::size_t{spellings} + Block - 1) / Block * 2);
    take(model->left, entries);
    take(model->right, entries);
    take(model->cost, entries);
    take(model->word, entries);
    take(model->forms, std::size_t{words} * 3);
    take(model->pool, pool);
    take(model->ranges, ranges);
    take(model->unknown, unknown);
    if (!good) {
        return nullptr;
    }
    return std::unique_ptr<Tokenizer>(new Tokenizer(std::move(model)));
}

std::vector<Token> Tokenizer::Read(std::u16string_view line) const {
    std::u16string text;
    std::vector<int> places; // of each unit of `text` in the line
    for (std::size_t i = 0; i < line.size(); ++i) {
        if (line[i] != u'\n' && line[i] != u'\r') {
            text += line[i];
            places.push_back(static_cast<int>(i));
        }
    }
    const Model& m = *model;
    const int size = static_cast<int>(text.size());
    struct Node {
        float cost;
        std::int32_t before; // the node it came from
        std::int32_t entry;  // -1 - its row for a guess
        int first;
        int length;
        std::uint16_t right;
    };
    std::vector<Node> nodes{{0.0F, -1, 0, 0, 0, 0}}; // the beginning of the line
    std::vector<std::vector<std::int32_t>> ending(text.size() + 1);
    ending[0].push_back(0);
    std::vector<CharClass> classes;
    classes.reserve(text.size());
    for (const char16_t unit : text) {
        classes.push_back(m.ClassOf(unit));
    }
    for (int at = 0; at < size; ++at) {
        std::vector<std::int32_t>& here = ending[static_cast<std::size_t>(at)];
        if (here.empty()) {
            continue;
        }
        const CharClass kind = classes[static_cast<std::size_t>(at)];
        if ((kind.Kinds() & SpaceKind) != 0) {
            // A word after a space follows the word before it.
            std::vector<std::int32_t>& next = ending[static_cast<std::size_t>(at) + 1];
            next.insert(next.end(), here.begin(), here.end());
            continue;
        }
        const auto add = [&](std::uint16_t left, std::uint16_t right, int cost, std::int32_t entry, int length) {
            float best = std::numeric_limits<float>::infinity();
            std::int32_t from = -1;
            for (const std::int32_t node : here) {
                const Node& before = nodes[static_cast<std::size_t>(node)];
                const float sum = before.cost + m.Between(before.right, left);
                if (sum < best) {
                    best = sum;
                    from = node;
                }
            }
            ending[static_cast<std::size_t>(at + length)].push_back(static_cast<std::int32_t>(nodes.size()));
            nodes.push_back({best + static_cast<float>(cost), from, entry, at, length, right});
        };
        bool any = false;
        m.Prefixes(std::u16string_view{text}.substr(static_cast<std::size_t>(at)), [&](const Model::Spelling& spelling) {
            any = true;
            for (std::uint32_t entry = spelling.entry; entry < spelling.entry + static_cast<std::uint32_t>(spelling.count); ++entry) {
                add(m.left[entry], m.right[entry], m.cost[entry], static_cast<std::int32_t>(entry), static_cast<int>(spelling.text.size()));
            }
        });
        if (any && !kind.Always()) {
            continue;
        }
        // Words that no spelling has: a run of characters of one class, and its first characters.
        const auto guess = [&](int length) {
            any = true;
            for (std::size_t row = 0; row < m.unknown.size(); ++row) {
                const Unknown& unknown = m.unknown[row];
                if (unknown.index == kind.Index()) {
                    add(static_cast<std::uint16_t>(unknown.left), static_cast<std::uint16_t>(unknown.right), unknown.cost,
                        -1 - static_cast<std::int32_t>(row), length);
                }
            }
        };
        int run = 1;
        while (at + run < size && (classes[static_cast<std::size_t>(at + run)].Kinds() & kind.Kinds()) != 0) {
            ++run;
        }
        const bool grouped = kind.Group() && run <= LongestGuess;
        if (grouped) {
            guess(run);
        }
        for (int length = 1; length <= std::min(kind.Length(), run); ++length) {
            if (!grouped || length != run) {
                guess(length);
            }
        }
        if (!any) {
            const char16_t unit = text[static_cast<std::size_t>(at)];
            guess(unit >= 0xD800 && unit < 0xDC00 && at + 1 < size ? 2 : 1);
        }
    }

    float best = std::numeric_limits<float>::infinity();
    std::int32_t last = -1;
    for (const std::int32_t node : ending.back()) {
        const Node& end = nodes[static_cast<std::size_t>(node)];
        if (const float cost = end.cost + m.Between(end.right, 0); cost < best) {
            best = cost;
            last = node;
        }
    }
    std::vector<Token> words;
    for (std::int32_t node = last; node > 0; node = nodes[static_cast<std::size_t>(node)].before) {
        const Node& each = nodes[static_cast<std::size_t>(node)];
        Token token;
        token.first = places[static_cast<std::size_t>(each.first)];
        token.length = places[static_cast<std::size_t>(each.first + each.length - 1)] + 1 - token.first;
        token.known = each.entry >= 0;
        token.shown = text.substr(static_cast<std::size_t>(each.first), static_cast<std::size_t>(each.length));
        token.base = token.shown;
        if (token.known) {
            const std::size_t word = std::size_t{m.word[static_cast<std::size_t>(each.entry)]} * 3;
            if (const std::u16string_view base = m.Text(m.forms[word]); !base.empty()) {
                token.base = base;
            }
            token.lemma = m.Text(m.forms[word + 1]);
            token.reading = m.Text(m.forms[word + 2]);
        }
        words.push_back(std::move(token));
    }
    std::reverse(words.begin(), words.end());
    return words;
}

} // namespace ReaderLookup
