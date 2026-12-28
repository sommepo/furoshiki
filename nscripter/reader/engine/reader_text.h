// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// The reading layer: what the engine writes on the screen, as text with a place for each
// character. The engine's own code calls ReaderText (its few lines are under READER_CORE), and
// once a frame a copy is laid out as the block of memory that reader/profiles/engine-nscripter.lua
// reads.

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

struct ReaderGlyph {
    int32_t x = 0, y = 0, w = 0, h = 0;
    uint32_t code = 0; ///< UTF-16; 10 is a line break, which has no place
    bool operator==(const ReaderGlyph&) const = default;
};

namespace ReaderText {

// ---- What the engine tells, on its own thread ----

/// The page was emptied, or a new one begun.
void PageCleared();
/// A character was written on the page.
void PageGlyph(const ReaderGlyph& glyph);
/// The script ended a line of the page.
void PageBreak();
/// The page waits for the player, or would if nothing were skipped; `last` when it ends there.
void PieceEnd(bool last, bool skipped);
/// The tag a script put before the line that begins now ("[name]"), in UTF-8, or nothing.
void Tag(const std::string& tag);
void RubyBegin();
void RubyEnd(const std::string& reading);
/// The next page glyphs are drawn for the backlog's screen, until its end.
void BacklogBegin();
void BacklogEnd();
/// A save was read: the page that comes next was on the screen before.
void Loaded();

/// What is on the screen besides the page, gathered whenever the engine lets a frame end.
struct Shown {
    bool page = false;    ///< the page's text is visible
    bool backlog = false; ///< the backlog's screen is up
    bool choice = false;  ///< the lines are a choice of the script's
    std::vector<std::vector<ReaderGlyph>> lines; ///< what can be picked, a line each
    int cursor = -1;      ///< which of them the pointer is on
    bool operator==(const Shown&) const = default;
};
void SetShown(Shown shown);

// ---- What the core reads ----

/// Lays the present state out in the block. Called between frames.
void Publish(uint32_t width, uint32_t height);
void Clear();
size_t BlockSize();
size_t ReadBlock(uint64_t offset, void* buffer, size_t size);

} // namespace ReaderText
