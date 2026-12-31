// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

// A game's letters taken out of its picture: the letters alone, see-through around their edges,
// and the text box as it would be without them. The letters can then be drawn anywhere over the
// box and look as the game drew them. It works on a see-through box too, as long as the letters
// stand out from what is behind them everywhere; where they do not, `clean` is false and the
// caller draws letters of its own on a plain panel.
//
// Pixels are 32 bits, 0xAARRGGBB, as QImage's and Android's Bitmap's are read.

#include <cstdint>
#include <vector>

namespace LetterCut {

struct Area {
    int x{};
    int y{};
    int width{};
    int height{};
};

struct Cut {
    /// The letters could be told from what is behind them.
    bool clean{};
    /// The picture without the letters, and the letters alone (premultiplied). Both are as large as
    /// the picture given, and empty where `clean` is false.
    std::vector<std::uint32_t> ground;
    std::vector<std::uint32_t> letters;
    /// Where each letter is in `letters`, in the order of the cells given: with its edges between two
    /// letters where the least of either is cut, as a game's letters stand a little beside their cells.
    std::vector<Area> places;
    /// How many of the letters are there, up to the last that is: a game that types its text out may not
    /// have come to the end of it.
    std::size_t written{};
    /// How far to the right and down the letters stand beside the cells given, all of them alike.
    int aside_x{};
    int aside_y{};
    /// The colour of the letters, and that of the box around them on average.
    std::uint32_t ink{0xFFF4F4F2};
    std::uint32_t average{0xFF1A1F27};
    /// The box inside its frame, as found in the picture, no larger than the box given.
    Area inside;
    /// The same with its frame above and below, as far as that is seen.
    Area framed;
};

/**
 * Cuts the letters in `cells` out of `pixels` (`stride` pixels from row to row). `erase`: other
 * places that are to be cleared in the ground, such as the readings the game prints itself. `box`: the
 * game's text box, which all of them are in. Any thread.
 */
[[nodiscard]] Cut Take(const std::uint32_t* pixels, int width, int height, int stride,
                       const std::vector<Area>& cells, const std::vector<Area>& erase, const Area& box);

} // namespace LetterCut
