// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// BIZ UDGothic (openbgi/fonts, SIL Open Font License 1.1), for games that count on the font of a
// Japanese Windows. NScripter gives every character a cell of the same width, and so does it.
// build-core.sh writes the array from the font's file.

#include <cstddef>

extern "C" {
extern const unsigned char reader_font_data[];
extern const size_t reader_font_size;
}
alignas(16) const unsigned char reader_font_data[] = {
#include "reader_font.inc"
};
const size_t reader_font_size = sizeof reader_font_data;
