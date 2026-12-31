// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#include "text/open_line.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include "text/unicode.h"

namespace OpenLine {
namespace {

// All of these are parts of the letters' size, or of the reading's or meaning's own size.
constexpr float ReadingSize = 0.42F;
constexpr float MeaningSize = 0.40F;
constexpr float ReadingBand = 1.12F; ///< What a reading takes above its row, of its size
constexpr float MeaningBand = 1.36F; ///< What a meaning takes below its row, of its size
constexpr float Overhang = 0.5F;     ///< How far a meaning may stand under a neighbour, of a letter
constexpr float ReadingOverhang = 0.35F;
constexpr float BetweenMeanings = 0.8F; ///< The least gap between two meanings, of their size
constexpr float BetweenReadings = 0.3F;
constexpr float MostGrowth = 0.9F; ///< How much the box may grow, of its height

/// How closely the rows are set. The first one that fits is taken.
struct Setting {
    float scale;
    float least_gap; ///< Between two rows, of a letter
    float most_gap;
    float growth;    ///< How much of MostGrowth may be used
    float type;      ///< How much larger than ReadingSize and MeaningSize the type is set
};
constexpr std::array<Setting, 8> Settings{{
    {1.0F, 0.30F, 0.45F, 0.0F, 1.2F},
    {1.0F, 0.20F, 0.30F, 0.0F, 1.1F},
    {1.0F, 0.12F, 0.20F, 0.0F, 1.0F},
    {0.94F, 0.12F, 0.12F, 0.0F, 1.0F},
    {0.88F, 0.10F, 0.10F, 0.0F, 1.0F},
    {0.88F, 0.12F, 0.12F, 0.5F, 1.0F},
    {0.82F, 0.10F, 0.10F, 0.0F, 1.0F},
    {0.82F, 0.12F, 0.12F, 1.0F, 1.0F},
}};

bool AnyOf(char32_t code, std::u32string_view codes) {
    return codes.find(code) != std::u32string_view::npos;
}
bool EndsSentence(char32_t code) {
    return AnyOf(code, U"。！？!?｡");
}
bool Closes(char32_t code) {
    return AnyOf(code, U"」』）)】〕］〉》”’");
}
/// Not at the start of a row.
bool NeverFirst(char32_t code) {
    return EndsSentence(code) || Closes(code) ||
           AnyOf(code, U"、，．,.・：；:;…‥ー〜～々ゝゞヽヾぁぃぅぇぉっゃゅょゎァィゥェォッャュョヮヵヶ");
}
/// Not at the end of a row.
bool NeverLast(char32_t code) {
    return AnyOf(code, U"「『（(【〔［〈《“‘");
}

float Median(std::vector<float> values) {
    if (values.empty()) {
        return 0;
    }
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::nth_element(values.begin(), middle, values.end());
    return *middle;
}

/// How far the letters run into each other's place, or stand apart: along the row.
struct Axis {
    bool vertical;
    [[nodiscard]] float Start(const Box& box) const { return vertical ? box.y : box.x; }
    [[nodiscard]] float Length(const Box& box) const { return vertical ? box.height : box.width; }
    [[nodiscard]] float End(const Box& box) const { return Start(box) + Length(box); }
    [[nodiscard]] float Across(const Box& box) const { return vertical ? box.CentreX() : box.CentreY(); }
};

class Setter {
public:
    explicit Setter(const Line& line_) : line{line_}, count{static_cast<int>(line_.letters.size())} {
        std::vector<float> sizes;
        for (const Letter& letter : line.letters) {
            // A full letter is as wide as it is high: a cell is often a little higher.
            sizes.push_back(letter.code >= 0x2E80 ? std::min(letter.at.width, letter.at.height) : letter.at.height * 0.92F);
        }
        em = Median(sizes);
        word_at.assign(static_cast<std::size_t>(count), -1);
        for (int w = 0; w < static_cast<int>(line.words.size()); ++w) {
            for (int i = std::max(0, line.words[W(w)].first); i <= std::min(count - 1, line.words[W(w)].last); ++i) {
                word_at[W(i)] = w;
            }
        }
        for (int i = 0; i < count; ++i) {
            if (i == 0 || line.letters[W(i)].row != line.letters[W(i - 1)].row) {
                game_rows.push_back(i);
            }
        }
        for (std::size_t r = 0; r < game_rows.size(); ++r) {
            std::vector<float> centres;
            for (int i = game_rows[r]; i < End(game_rows, r); ++i) {
                centres.push_back(line.letters[W(i)].at.CentreY());
            }
            row_centres.push_back(Median(centres));
        }
        MeasureColumn();
    }

    [[nodiscard]] float Em() const { return em; }

    /// Sets the line with the words of `helped` opened. Nothing when it does not fit.
    [[nodiscard]] std::optional<Opened> Set(const std::vector<bool>& helped, const Setting& setting) {
        help = &helped;
        scale = setting.scale;
        reading_size = std::max(line.least_type, em * ReadingSize * setting.type);
        meaning_size = std::max(line.least_type, em * MeaningSize * setting.type);
        std::vector<Row> rows = Divide();
        const float letter = em * scale;
        const float game_gap = row_centres.size() > 1 ? Pitch() - em : em * 0.35F;
        const float gap = std::clamp(game_gap, em * setting.least_gap, em * setting.most_gap);
        float height = 0;
        for (Row& row : rows) {
            for (int i = row.first; i < row.end; ++i) {
                const int w = word_at[W(i)];
                if (w < 0 || !helped[W(w)]) {
                    continue;
                }
                row.above = line.words[W(w)].readings.empty() ? row.above : reading_size * ReadingBand;
                row.below = line.words[W(w)].meaning_ems > 0 ? meaning_size * MeaningBand : row.below;
            }
            height += row.above + letter + row.below;
        }
        height += gap * static_cast<float>(rows.size() - 1);

        Opened opened;
        opened.scale = scale;
        opened.inside = line.inside;
        if (const float more = height - line.inside.height; more > 0.5F) {
            if (more > line.inside.height * MostGrowth * setting.growth || !Grow(opened.inside, more)) {
                return std::nullopt;
            }
        }
        // As near to where the game has its first row as the room lets it.
        const float wanted = row_centres.front() - em / 2 - rows.front().above;
        float top = std::clamp(wanted, opened.inside.y, std::max(opened.inside.y, opened.inside.Bottom() - height));
        opened.letters.resize(W(count));
        opened.rows.resize(W(count));
        for (std::size_t r = 0; r < rows.size(); ++r) {
            const Row& row = rows[r];
            const float centre = top + row.above + letter / 2;
            for (int i = row.first; i < row.end; ++i) {
                const Letter& from = line.letters[W(i)];
                const float off = (from.at.CentreY() - row_centres[W(GameRow(i))]) * scale;
                opened.letters[W(i)] = {row.x[W(i - row.first)], centre + off - from.at.height * scale / 2,
                                        from.at.width * scale, from.at.height * scale};
                opened.rows[W(i)] = static_cast<int>(r);
            }
            for (OpenLine::Set set : row.sets) {
                set.at.y = set.reading >= 0 ? centre - letter / 2 - reading_size * (ReadingBand - 0.06F)
                                            : centre + letter / 2 + meaning_size * (MeaningBand - 1.0F) * 0.75F;
                (set.reading >= 0 ? opened.readings : opened.meanings).push_back(set);
            }
            top += row.above + letter + row.below + gap;
        }
        return opened;
    }

    /// Vertical text: readings at the right of their letters, the columns apart as far as needed.
    [[nodiscard]] std::optional<Opened> SetColumns(const std::vector<bool>& helped, bool tight) {
        const std::size_t columns = game_rows.size();
        std::vector<float> centres;
        std::vector<bool> read(columns, false);
        for (std::size_t c = 0; c < columns; ++c) {
            std::vector<float> across;
            for (int i = game_rows[c]; i < End(game_rows, c); ++i) {
                across.push_back(line.letters[W(i)].at.CentreX());
                const int w = word_at[W(i)];
                read[c] = read[c] || (w >= 0 && helped[W(w)] && !line.words[W(w)].readings.empty());
            }
            centres.push_back(Median(across));
        }
        const float size = std::max(line.least_type, em * (tight ? 0.36F : ReadingSize));
        const float band = size * 1.08F;
        std::vector<float> to = centres;
        // From the right: the first column needs its room inside the box, each other one beside the last.
        float edge = std::max(line.inside.Right(), centres.front() + em / 2);
        for (std::size_t c = 0; c < columns; ++c) {
            to[c] = std::min(centres[c], edge - (read[c] ? band : 0) - em / 2);
            if (c > 0) {
                to[c] = std::min(to[c], to[c - 1] - (centres[c - 1] - centres[c]) * (tight ? 0.0F : 0.9F) - (tight ? em : 0));
            }
            edge = to[c] - em / 2;
        }
        Opened opened;
        opened.inside = line.inside;
        if (const float over = line.inside.x - edge; over > 0.5F) {
            if (edge < line.limits.x || over > line.inside.width * 0.3F) {
                return std::nullopt;
            }
            opened.inside.x -= over;
            opened.inside.width += over;
        }
        opened.letters.resize(W(count));
        opened.rows.resize(W(count));
        for (std::size_t c = 0; c < columns; ++c) {
            float taken = -std::numeric_limits<float>::infinity();
            for (int i = game_rows[c]; i < End(game_rows, c); ++i) {
                opened.letters[W(i)] = line.letters[W(i)].at;
                opened.letters[W(i)].x += to[c] - centres[c];
                opened.rows[W(i)] = static_cast<int>(c);
            }
            for (int w = 0; w < static_cast<int>(line.words.size()); ++w) {
                const Word& word = line.words[W(w)];
                for (std::size_t r = 0; helped[W(w)] && r < word.readings.size(); ++r) {
                    // The part of it in this column: a word that goes on in the next has its reading where
                    // it begins, unless more of its letters are there.
                    const Reading& reading = word.readings[r];
                    if (ColumnOf(reading) != c) {
                        continue;
                    }
                    float top = std::numeric_limits<float>::infinity();
                    float bottom = -top;
                    for (int i = std::max(reading.first, game_rows[c]); i <= std::min(reading.last, End(game_rows, c) - 1); ++i) {
                        top = std::min(top, line.letters[W(i)].at.y);
                        bottom = std::max(bottom, line.letters[W(i)].at.Bottom());
                    }
                    const float room = bottom - top + em * 0.5F;
                    const float own = std::max(size * 0.72F, std::min(size, reading.ems > 0 ? room / reading.ems : size));
                    const float tall = reading.ems * own;
                    const float at = std::max(taken, (top + bottom - tall) / 2);
                    taken = at + tall + own * 0.2F;
                    opened.readings.push_back({w, static_cast<int>(r), {to[c] + em / 2 + size * 0.04F, at, own, tall}, own});
                }
            }
        }
        return opened;
    }

private:
    struct Row {
        int first{};
        int end{};
        std::vector<float> x;
        std::vector<OpenLine::Set> sets;
        float right{}; ///< Of the letters and what is set with them
        float above{};
        float below{};
    };

    static std::size_t W(int index) { return static_cast<std::size_t>(index); }
    [[nodiscard]] int End(const std::vector<int>& starts, std::size_t row) const {
        return row + 1 < starts.size() ? starts[row + 1] : count;
    }
    [[nodiscard]] int GameRow(int letter) const {
        const auto next = std::upper_bound(game_rows.begin(), game_rows.end(), letter);
        return static_cast<int>(next - game_rows.begin()) - 1;
    }
    /// The game's own distance from row to row.
    [[nodiscard]] float Pitch() const {
        std::vector<float> steps;
        for (std::size_t r = 1; r < row_centres.size(); ++r) {
            steps.push_back(std::abs(row_centres[r] - row_centres[r - 1]));
        }
        return Median(steps);
    }
    [[nodiscard]] std::size_t ColumnOf(const Reading& reading) const {
        const int middle = (reading.first + reading.last) / 2;
        return W(GameRow(middle));
    }

    /// Where rows begin and how far they may go, and whether the game centres them.
    void MeasureColumn() {
        left = std::numeric_limits<float>::infinity();
        float right = -left;
        float least_off = left;
        float most_off = -left;
        for (std::size_t r = 0; r < game_rows.size(); ++r) {
            const float from = line.letters[W(game_rows[r])].at.x;
            const float to = line.letters[W(End(game_rows, r) - 1)].at.Right();
            row_lefts.push_back(from);
            left = std::min(left, from);
            right = std::max(right, to);
            const float off = (from + to) / 2 - line.inside.CentreX();
            least_off = std::min(least_off, off);
            most_off = std::max(most_off, off);
        }
        // The box has the same margin at both sides, as a rule. A row that goes further shows that it has not.
        limit = std::max(right, line.inside.Right() - (left - line.inside.x));
        const auto [low, high] = std::minmax_element(row_lefts.begin(), row_lefts.end());
        centred = std::max(std::abs(least_off), std::abs(most_off)) < em * 0.6F && left - line.inside.x > em * 1.5F &&
                  (row_lefts.size() == 1 || *high - *low > em * 0.4F);
    }

    /// A place where a row may end: `at` is the first letter of the next one.
    [[nodiscard]] bool Breaks(int at) const {
        if (at <= 0 || at >= count) {
            return false;
        }
        const int before = word_at[W(at - 1)];
        return (before < 0 || before != word_at[W(at)]) && !NeverFirst(line.letters[W(at)].code) &&
               !NeverLast(line.letters[W(at - 1)].code);
    }

    /// Sets the letters [first, end) as one row that begins at `from`.
    [[nodiscard]] Row SetRow(int first, int end, float from, bool tight) const {
        Row row;
        row.first = first;
        row.end = end;
        const float letter = em * scale;
        float pen = from;       // the right edge of the letter before
        float clear = from;     // where the letter after the word before may stand, by what that word has
        int clear_from = first; // that letter
        float meaning_to = -std::numeric_limits<float>::infinity();
        float reading_to = meaning_to;
        for (int i = first; i < end; ++i) {
            const Letter& at = line.letters[W(i)];
            float gap = 0;
            if (i > first && line.letters[W(i - 1)].row == at.row) {
                gap = (at.at.x - line.letters[W(i - 1)].at.Right()) * scale;
                gap = tight ? std::min(gap, letter * 0.04F) : gap;
            }
            float x = i >= clear_from ? std::max(pen + gap, clear) : pen + gap;
            const int w = word_at[W(i)];
            const bool begins = w >= 0 && (*help)[W(w)] && line.words[W(w)].first == i && line.words[W(w)].last < end;
            if (begins) {
                const Word& word = line.words[W(w)];
                const float word_width = Width(word.first, word.last, tight);
                const float meaning = word.meaning_ems * meaning_size;
                if (meaning > 0) {
                    // Centred under the word, except where a row begins.
                    const float off = i == first && !centred ? std::max(0.0F, (word_width - meaning) / 2) : (word_width - meaning) / 2;
                    if (i > first) {
                        x = std::max(x, meaning_to + meaning_size * BetweenMeanings - off);
                        x = std::max(x, pen + gap - letter * Overhang - off);
                    } else if (centred) {
                        x = std::max(x, from - off);
                    }
                    row.sets.push_back({w, -1, {x + off, 0, meaning, meaning_size}, meaning_size});
                    meaning_to = x + off + meaning;
                }
                const float before = x;
                for (std::size_t r = 0; r < word.readings.size(); ++r) {
                    const Reading& reading = word.readings[r];
                    const float lead = reading.first > word.first ? Width(word.first, reading.first - 1, tight) + Gap(reading.first, tight) : 0;
                    const float base = Width(reading.first, reading.last, tight);
                    const float own = std::max(reading_size * 0.8F,
                                               std::min(reading_size, reading.ems > 0 ? (base + letter * 0.3F) / reading.ems : reading_size));
                    const float width = reading.ems * own;
                    float at_x = x + lead + (base - width) / 2;
                    const float least = std::max(reading_to + own * BetweenReadings, pen + gap - letter * ReadingOverhang);
                    if (at_x < least && i > first) {
                        x += least - at_x;
                        at_x = least;
                    } else if (at_x < from - letter * 0.2F) {
                        at_x = from - letter * 0.2F;
                    }
                    row.sets.push_back({w, static_cast<int>(r), {at_x, 0, width, own}, own});
                    reading_to = at_x + width;
                }
                if (x > before && meaning > 0) {
                    for (OpenLine::Set& set : row.sets) {
                        if (set.word == w && set.reading < 0) {
                            set.at.x += x - before;
                        }
                    }
                    meaning_to += x - before;
                }
                clear = x + word_width;
                clear_from = word.last + 1;
                if (meaning > word_width) {
                    clear = std::max(clear, meaning_to - letter * Overhang);
                }
                if (!word.readings.empty() && word.readings.back().last == word.last) {
                    clear = std::max(clear, reading_to - letter * ReadingOverhang);
                }
            }
            row.x.push_back(x);
            pen = x + at.at.width * scale;
        }
        row.right = pen;
        for (const OpenLine::Set& set : row.sets) {
            row.right = std::max(row.right, set.at.Right());
        }
        return row;
    }
    [[nodiscard]] float Gap(int letter, bool tight) const {
        if (letter <= 0 || line.letters[W(letter - 1)].row != line.letters[W(letter)].row) {
            return 0;
        }
        const float gap = (line.letters[W(letter)].at.x - line.letters[W(letter - 1)].at.Right()) * scale;
        return tight ? std::min(gap, em * scale * 0.04F) : gap;
    }
    [[nodiscard]] float Width(int first, int last, bool tight) const {
        float width = 0;
        for (int i = first; i <= last; ++i) {
            width += line.letters[W(i)].at.width * scale + (i > first ? Gap(i, tight) : 0);
        }
        return width;
    }

    /// Moves the last meaning of a row that sticks out at its end to the left, as far as there is room.
    void PullIn(Row& row) const {
        if (row.right <= limit + 0.5F || row.sets.empty()) {
            return;
        }
        OpenLine::Set* last = nullptr;
        float before = left;
        for (OpenLine::Set& set : row.sets) {
            if (set.reading < 0) {
                before = last != nullptr ? last->at.Right() + meaning_size * BetweenMeanings : before;
                last = &set;
            }
        }
        if (last != nullptr && last->at.Right() > limit) {
            last->at.x = std::max(before, limit - last->at.width);
        }
        row.right = row.x.back() + line.letters[W(row.end - 1)].at.width * scale;
        for (const OpenLine::Set& set : row.sets) {
            row.right = std::max(row.right, set.at.Right());
        }
    }

    /// The rows as they are when open: the game's own, as long as each has room for what it carries.
    [[nodiscard]] std::vector<Row> Divide() const {
        std::vector<int> starts = game_rows;
        // A word that goes over the end of a row stands whole in the next one.
        for (std::size_t r = 1; r < starts.size(); ++r) {
            const int w = word_at[W(starts[r])];
            if (w >= 0 && (*help)[W(w)] && line.words[W(w)].first < starts[r] && line.words[W(w)].first > starts[r - 1]) {
                starts[r] = line.words[W(w)].first;
            }
        }
        std::vector<Row> rows;
        for (std::size_t r = 0; r < starts.size(); ++r) {
            const int first = starts[r];
            const int end = End(starts, r);
            const float from = first == game_rows[W(GameRow(first))] && !centred ? line.letters[W(first)].at.x : left;
            Row row = SetRow(first, end, from, false);
            PullIn(row);
            if (row.right > limit + 0.5F) {
                row = SetRow(first, end, from, true);
                PullIn(row);
            }
            if (row.right > limit + 0.5F) {
                int cut = -1;
                for (int at = end - 1; at > first && cut < 0; --at) {
                    if (!Breaks(at)) {
                        continue;
                    }
                    Row shorter = SetRow(first, at, from, false);
                    PullIn(shorter);
                    if (shorter.right <= limit + 0.5F) {
                        cut = at;
                        row = std::move(shorter);
                    }
                }
                if (cut > 0) {
                    // What has no room goes on in front of the next row, unless a sentence ended here.
                    const char32_t last = line.letters[W(end - 1)].code;
                    if (r + 1 < starts.size() && !line.separate && !EndsSentence(last) && !Closes(last)) {
                        starts[r + 1] = cut;
                    } else {
                        starts.insert(starts.begin() + static_cast<std::ptrdiff_t>(r) + 1, cut);
                    }
                }
            }
            if (centred) {
                const float shift = line.inside.CentreX() - (from + row.right) / 2;
                for (float& x : row.x) {
                    x += shift;
                }
                for (OpenLine::Set& set : row.sets) {
                    set.at.x += shift;
                }
            }
            rows.push_back(std::move(row));
        }
        return rows;
    }

    /// Makes `inside` higher by `more`: away from the edge of the picture it is near.
    [[nodiscard]] bool Grow(Box& inside, float more) const {
        const float above = std::max(0.0F, inside.y - line.limits.y);
        const float below = std::max(0.0F, line.limits.Bottom() - inside.Bottom());
        if (above + below < more) {
            return false;
        }
        const bool up_first = inside.CentreY() >= line.limits.CentreY();
        const float up = up_first ? std::min(above, more) : more - std::min(below, more);
        inside.y -= up;
        inside.height += more;
        return true;
    }

    const Line& line;
    int count{};
    float em{};
    float scale{1};
    float reading_size{};
    float meaning_size{};
    const std::vector<bool>* help{};
    std::vector<int> word_at;   ///< The word each letter is in, -1 for none
    std::vector<int> game_rows; ///< The first letter of each of the game's rows
    std::vector<float> row_centres;
    std::vector<float> row_lefts;
    float left{};
    float limit{};
    bool centred{};
};

/// The line as the game has it.
Opened Closed(const Line& line) {
    Opened opened;
    for (const Letter& letter : line.letters) {
        opened.letters.push_back(letter.at);
        opened.rows.push_back(letter.row);
    }
    opened.inside = line.inside;
    return opened;
}

} // namespace

Stretch SentenceAt(const std::vector<Letter>& letters, int at) {
    const int count = static_cast<int>(letters.size());
    if (count == 0) {
        return {0, -1};
    }
    at = at < 0 || at >= count ? count - 1 : at;
    const auto code = [&letters](int i) { return letters[static_cast<std::size_t>(i)].code; };
    // An end is the last of the marks that close a sentence: 。」 is one end.
    const auto ends = [&](int i) {
        int back = i;
        while (back > 0 && Closes(code(back))) {
            --back;
        }
        const bool more = i + 1 < count && (Closes(code(i + 1)) || EndsSentence(code(i + 1)));
        return EndsSentence(code(back)) && !more;
    };
    int first = at;
    while (first > 0 && !ends(first - 1)) {
        --first;
    }
    int last = at;
    while (last < count - 1 && !ends(last)) {
        ++last;
    }
    return {first, last};
}

Opened Open(const Line& line) {
    if (line.letters.empty()) {
        return Closed(line);
    }
    std::vector<bool> helped;
    bool any = false;
    for (const Word& word : line.words) {
        const bool inside = word.first >= 0 && word.last >= word.first && word.last < static_cast<int>(line.letters.size());
        helped.push_back(inside && (!word.readings.empty() || (word.meaning_ems > 0 && !line.vertical)));
        any = any || helped.back();
    }
    if (!any) {
        return Closed(line);
    }
    Setter setter(line);
    const auto set = [&](const std::vector<bool>& words) -> std::optional<Opened> {
        if (line.vertical) {
            auto columns = setter.SetColumns(words, false);
            return columns ? columns : setter.SetColumns(words, true);
        }
        for (const Setting& setting : Settings) {
            if (auto opened = setter.Set(words, setting)) {
                return opened;
            }
        }
        return std::nullopt;
    };
    if (auto opened = set(helped)) {
        return *opened;
    }
    // No room for all of them: the sentence the player is at, then fewer of its words, those
    // furthest away first.
    const int count = static_cast<int>(line.letters.size());
    const int at = line.at < 0 || line.at >= count ? count - 1 : line.at;
    const Stretch sentence = SentenceAt(line.letters, at);
    std::vector<int> words;
    for (int w = 0; w < static_cast<int>(line.words.size()); ++w) {
        const Word& word = line.words[static_cast<std::size_t>(w)];
        if (helped[static_cast<std::size_t>(w)] && word.first >= sentence.first && word.last <= sentence.last) {
            words.push_back(w);
        }
    }
    const auto away = [&](int w) {
        const Word& word = line.words[static_cast<std::size_t>(w)];
        return at < word.first ? word.first - at : at > word.last ? at - word.last : 0;
    };
    std::stable_sort(words.begin(), words.end(), [&](int a, int b) { return away(a) < away(b); });
    for (; !words.empty(); words.pop_back()) {
        std::vector<bool> some(line.words.size(), false);
        for (const int w : words) {
            some[static_cast<std::size_t>(w)] = true;
        }
        if (auto opened = set(some)) {
            opened->in_part = true;
            return *opened;
        }
    }
    Opened closed = Closed(line);
    closed.in_part = true;
    return closed;
}

bool NeedsHelp(const Facts& word, std::int64_t limit, bool ranked) {
    if (!word.found || word.ignored || word.function || word.one_kana) {
        return false;
    }
    if (word.anki) {
        return word.is_new;
    }
    if (ranked && word.rank) {
        return *word.rank > limit;
    }
    return word.kanji;
}

namespace {

constexpr std::size_t MostWords = 3;
constexpr std::size_t MostLetters = 22;
constexpr std::size_t MostJapanese = 11;

std::size_t Letters(std::string_view text) {
    std::size_t count = 0;
    for (std::size_t at = 0; at < text.size(); ++count) {
        static_cast<void>(Text::Next(text, at));
    }
    return count;
}

/// Without what stands in brackets, and without the space that leaves.
std::string WithoutAsides(std::string_view text) {
    std::string out;
    int depth = 0;
    for (std::size_t at = 0; at < text.size();) {
        const char32_t code = Text::Next(text, at);
        if (AnyOf(code, U"(（[［〔【")) {
            ++depth;
        } else if (AnyOf(code, U")）]］〕】")) {
            depth = std::max(0, depth - 1);
        } else if (depth == 0 && !(code == U' ' && (out.empty() || out.back() == ' '))) {
            Text::Append(out, code);
        }
    }
    return Text::Trimmed(out);
}

std::vector<std::string> Split(const std::string& text, std::u32string_view at_codes) {
    std::vector<std::string> parts(1);
    for (std::size_t at = 0; at < text.size();) {
        const char32_t code = Text::Next(text, at);
        if (AnyOf(code, at_codes)) {
            parts.emplace_back();
        } else {
            Text::Append(parts.back(), code);
        }
    }
    std::vector<std::string> out;
    for (const std::string& part : parts) {
        if (std::string trimmed = Text::Trimmed(part); !trimmed.empty()) {
            out.push_back(std::move(trimmed));
        }
    }
    return out;
}

bool IsJapanese(std::string_view text) {
    for (std::size_t at = 0; at < text.size();) {
        const char32_t code = Text::Next(text, at);
        if ((code >= 0x3041 && code <= 0x30FF) || (code >= 0x3400 && code <= 0x9FFF)) {
            return true;
        }
    }
    return false;
}

/// Words that say nothing at the end of a gloss that is cut short.
bool Hangs(const std::string& word) {
    static constexpr std::array<std::string_view, 20> Words{"a",  "an", "and", "as",   "at",  "be", "by",  "for",  "from", "in",
                                                            "is", "of", "on",  "one's", "or", "the", "to", "with", "that", "into"};
    return std::find(Words.begin(), Words.end(), word) != Words.end();
}

} // namespace

namespace {
/// An arrow to another entry, not a meaning.
bool IsPointer(const std::string& gloss) {
    std::size_t at = 0;
    const char32_t first = gloss.empty() ? U' ' : Text::Next(gloss, at);
    return (first >= 0x2190 && first <= 0x21FF) || (first >= 0x27F0 && first <= 0x27FF) || (first >= 0x2900 && first <= 0x297F);
}
} // namespace

std::string ShortMeaning(std::string_view definition) {
    const std::string plain = WithoutAsides(definition);
    if (IsPointer(plain)) {
        return {};
    }
    if (IsJapanese(plain)) {
        const std::vector<std::string> sentences = Split(plain, U"。；;\n");
        std::string out = sentences.empty() ? std::string{} : sentences.front();
        if (Letters(out) > MostJapanese) {
            const std::vector<std::string> parts = Split(out, U"、，");
            out = parts.empty() ? out : parts.front();
        }
        if (Letters(out) > MostJapanese) {
            std::string cut;
            std::size_t at = 0;
            for (std::size_t i = 0; i + 1 < MostJapanese; ++i) {
                Text::Append(cut, Text::Next(out, at));
            }
            out = cut + "…";
        }
        return out;
    }
    std::vector<std::string> glosses = Split(plain, U";；\n");
    std::erase_if(glosses, IsPointer);
    for (std::string& gloss : glosses) {
        if (gloss.starts_with("to ") && gloss.size() > 3) {
            gloss.erase(0, 3);
        }
    }
    const auto fits = [](const std::string& gloss) {
        return Split(gloss, U" ").size() <= MostWords && Letters(gloss) <= MostLetters;
    };
    for (std::size_t i = 0; i < std::min<std::size_t>(glosses.size(), 4); ++i) {
        if (!fits(glosses[i])) {
            continue;
        }
        // Two short glosses say more than one: a single English word has too many meanings.
        if (i + 1 < glosses.size() && Split(glosses[i], U" ").size() == 1 && Split(glosses[i + 1], U" ").size() == 1 &&
            Letters(glosses[i]) + Letters(glosses[i + 1]) <= 13) {
            return glosses[i] + ", " + glosses[i + 1];
        }
        return glosses[i];
    }
    if (glosses.empty()) {
        return {};
    }
    std::vector<std::string> words = Split(glosses.front(), U" ");
    words.resize(std::min(words.size(), MostWords));
    while (words.size() > 1 && Hangs(words.back())) {
        words.pop_back();
    }
    std::string out;
    for (const std::string& word : words) {
        out += (out.empty() ? "" : " ") + word;
    }
    while (!out.empty() && (out.back() == ',' || out.back() == ':')) {
        out.pop_back();
    }
    return out + "…";
}

float Eased(float progress) {
    const float t = std::clamp(progress, 0.0F, 1.0F);
    return t < 0.5F ? 4 * t * t * t : 1 - std::pow(-2 * t + 2, 3.0F) / 2;
}

} // namespace OpenLine
