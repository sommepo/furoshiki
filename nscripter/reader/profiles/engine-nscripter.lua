-- reader: no hooks
-- reader: console nscripter
-- reader: engine nscripter
-- reader: modules NSCRIPTER
-- reader: reads Dialogue, speakers, narration, ruby and choices
--
-- Every NScripter game played in the NScripter core. A game with no script of its own is read by
-- this one, as the core names the engine as the game's module; a game's own script asks for it
-- with "-- reader: uses nscripter". Written with Narcissu (2005) and a made-up game.
--
-- The core has no processor: the engine writes the page's text, with each character's place in the
-- picture, into a block that the core shows as its memory (nscripter/reader/engine/reader_text.cpp,
-- from 0x10000000), and this script reads it once a frame.
--
-- A page fills the screen and is read in pieces: the engine writes until the game's script waits
-- for a click, goes on on the same page and empties it at its end. Each piece is a line of its own
-- with a window name of its own ("message", "message2"), so that every word of the page can be
-- clicked until the page goes. What the player can pick is a choice when it is one of the engine's
-- commands. The engine's menus are not read: a word there would take the click that chooses it. The
-- backlog is read on the channel "menu", which is never counted.

local BASE = 0x10000000
local MAGIC = 0x5243534E
local GLYPH, PIECE, RUBY = 20, 8, 64
local PAGE_AT = BASE + 256
local PIECE_AT = PAGE_AT + 4096 * GLYPH
local RUBY_AT = PIECE_AT + 512 * PIECE
local BACKLOG_AT = RUBY_AT + 512 * RUBY
local PICK_AT = BACKLOG_AT + 4096 * GLYPH
local VISIBLE, BACKLOG, CHOICE = 1, 4, 8
-- A piece counts once it was there for this many frames: a player who clicks through reads nothing.
local SETTLE = 6
-- Text that no wait ends, before a picture or a pause: sooner where it ends a sentence.
local OPEN_ENDED, OPEN = 30, 90
local SKIPPED = 20
local ENDINGS = { ["。"] = true, ["」"] = true, ["』"] = true, ["）"] = true, ["！"] = true, ["？"] = true, ["…"] = true,
                  ["―"] = true, ["♪"] = true, ["】"] = true, ["．"] = true }
local OPENINGS = { ["　"] = true, ["「"] = true, ["『"] = true, ["（"] = true, ["【"] = true, ["“"] = true, ["・"] = true,
                   ["■"] = true, ["◆"] = true, ["●"] = true, ["★"] = true }

local view = { 640, 480 }
local page = nil           -- { number, cells, parts, quiet, pieces }
local last_page = nil      -- the texts of the page before, by part
local loads = 0
local picks = { key = "" } -- what can be picked
local backlog = { key = "" }
local choice_sent = nil

local function is_space(c)
    return c == " " or c == "　" or c == "\n"
end

local function window_name(n)
    return n == 1 and "message" or "message" .. n
end

-- `count` characters of a table, from the one after `from`, put at the end of `cells`.
local function read(cells, at, from, count)
    if count <= from then return end
    local data = ""
    for start = from, count - 1, 200 do
        data = data .. (mem.read(at + start * GLYPH, (math.min(count, start + 200) - start) * GLYPH) or "")
    end
    for i = 0, #data // GLYPH - 1 do
        local x, y, w, h, code = string.unpack("<i4i4i4i4I4", data, i * GLYPH + 1)
        if code == 0 or (code >= 0xD800 and code < 0xE000) then code = 0x25A1 end
        cells[#cells + 1] = { c = utf8.char(code), box = code ~= 10 and { x, y, w, h } }
    end
end

local function rubies(count)
    local found = {}
    for i = 0, count - 1 do
        local at = RUBY_AT + i * RUBY
        found[#found + 1] = { from = mem.u32(at), count = mem.u32(at + 4), text = mem.cstr(at + 8, RUBY - 8) or "" }
    end
    return found
end

-- cells[from..to] as a text, its places and its ruby. The script's line breaks are the page's
-- layout: one stays only where a sentence ends or something new begins.
local function slice(cells, from, to, readings)
    while from <= to and is_space(cells[from].c) do from = from + 1 end
    while to >= from and is_space(cells[to].c) do to = to - 1 end
    local text, glyphs, place = {}, {}, {}
    for i = from, to do
        local cell = cells[i]
        local keep = true
        if cell.c == "\n" then
            local after = cells[i + 1].c
            keep = text[#text] ~= "\n" and after ~= "\n" and (ENDINGS[text[#text]] or OPENINGS[after])
        elseif cell.c == "　" and text[#text] == "\n" then
            keep = false
        end
        if keep then
            text[#text + 1] = cell.c
            glyphs[#glyphs + 1] = cell.box
            place[i] = #text - 1
        end
    end
    local ruby = {}
    for _, r in ipairs(readings or {}) do
        local first, last = place[r.from + 1], place[r.from + r.count]
        if r.count > 0 and first and last and r.text ~= "" then
            ruby[#ruby + 1] = { first, last - first + 1, r.text }
        end
    end
    return table.concat(text), glyphs, ruby, from
end

-- Who says the text that begins at cells[from]: the script's tag for the line, "[name/...]".
local function speaker_at(readings, from)
    local name = nil
    for _, r in ipairs(readings) do
        if r.count == 0 and r.from < from then name = r.text end
    end
    name = name and name:match("^[^/|]*")
    return name ~= "" and name or nil
end

local function show(part, n)
    reader.layout(window_name(n), { space = view, glyphs = part.glyphs })
end

local function close(p)
    if p and p.shown then
        for n in ipairs(p.parts) do reader.layout(window_name(n), nil) end
        p.shown = false
    end
end

local function add_part(to, silent)
    local from = #page.parts > 0 and page.parts[#page.parts].to + 1 or 1
    local text, glyphs, ruby, start = slice(page.cells, from, to, page.rubies)
    local speaker = speaker_at(page.rubies, start)
    local name = text:match("^【([^】]+)】")
    if name and utf8.len(name) <= 14 and #text > #name + 6 then
        speaker = name
        text, glyphs, ruby = slice(page.cells, start + utf8.len(name) + 2, to, page.rubies)
    end
    if text == "" then return end
    local n = #page.parts + 1
    local part = { to = to, text = text, glyphs = glyphs }
    page.parts[n] = part
    -- A loaded save shows the page that it was made on again.
    local known = page.again and last_page and last_page[n] == text
    if not known then
        page.again = false
        reader.emit({ text = text, speaker = speaker, ruby = ruby, window = window_name(n), channel = silent and "menu" or nil })
        if not silent then choice_sent = nil end
    end
    if page.shown then show(part, n) end
end

local function read_page(flags)
    local number, count = mem.u32(BASE + 24), mem.u32(BASE + 28)
    if not page or page.number ~= number or count < #page.cells then
        close(page)
        if page and #page.parts > 0 then
            last_page = {}
            for n, part in ipairs(page.parts) do last_page[n] = part.text end
        end
        local again = page and page.again and #page.parts == 0
        page = { number = number, cells = {}, parts = {}, pieces = {}, rubies = {}, quiet = 0, again = again }
    end
    local now = mem.u32(BASE + 52)
    if now ~= loads then
        loads = now
        page.again = true
    end
    if count > #page.cells then
        read(page.cells, PAGE_AT, #page.cells, count)
        page.quiet = 0
    end
    page.rubies = rubies(mem.u32(BASE + 36))
    for i = #page.pieces, mem.u32(BASE + 32) - 1 do
        page.pieces[i + 1] = { to = mem.u32(PIECE_AT + i * PIECE),
                               skipped = mem.u32(PIECE_AT + i * PIECE + 4) ~= 0, frames = 0 }
    end
    page.visible = flags & VISIBLE ~= 0
end

local function follow_page(choosing)
    if not page then return end
    if not page.visible then
        close(page)
        return
    end
    if not page.shown then
        page.shown = true
        for n, part in ipairs(page.parts) do show(part, n) end
    end
    page.quiet = page.quiet + 1
    local done = #page.parts > 0 and page.parts[#page.parts].to or 0
    for _, piece in ipairs(page.pieces) do
        piece.frames = piece.frames + 1
        if piece.to > done then
            if piece.frames < (piece.skipped and SKIPPED or SETTLE) then return end
            add_part(piece.to, piece.skipped)
            done = piece.to
        end
    end
    local to = #page.cells
    if to > done then
        while to > done and is_space(page.cells[to].c) do to = to - 1 end
        if to > done then
            local wait = choosing and SETTLE or ENDINGS[page.cells[to].c] and OPEN_ENDED or OPEN
            if page.quiet >= wait then add_part(to, false) end
        end
    end
end

local function follow_picks(flags)
    if picks.dirty then
        picks.dirty = false
        local cells, key = {}, ""
        if flags & CHOICE ~= 0 then read(cells, PICK_AT, 0, mem.u32(BASE + 44)) end
        for _, cell in ipairs(cells) do key = key .. cell.c end
        if key ~= picks.key then
            if picks.up then reader.layout("choice", nil) end
            picks = { key = key, cells = cells, frames = 0 }
        end
        picks.cursor = mem.s32(BASE + 48)
    end
    if picks.key == "" then return end
    picks.frames = picks.frames + 1
    if not picks.up and picks.frames >= SETTLE then
        -- A line each, without the spaces at its ends.
        local text, glyphs, line = {}, {}, {}
        local function finish()
            local from, to = 1, #line
            while from <= to and is_space(line[from].c) do from = from + 1 end
            while to >= from and is_space(line[to].c) do to = to - 1 end
            if from <= to then
                if #text > 0 then
                    text[#text + 1], glyphs[#glyphs + 1] = "\n", false
                end
                for i = from, to do
                    text[#text + 1], glyphs[#glyphs + 1] = line[i].c, line[i].box
                end
            end
            line = {}
        end
        for _, cell in ipairs(picks.cells) do
            if cell.c == "\n" then finish() else line[#line + 1] = cell end
        end
        finish()
        text = table.concat(text)
        -- The list comes up again after a menu: the same choice is not sent twice.
        if choice_sent ~= text then
            reader.emit({ text = text, channel = "choice", window = "choice" })
            choice_sent = text
        end
        reader.layout("choice", { space = view, glyphs = glyphs })
        picks.up = true
        picks.told = nil
    end
    if picks.up and picks.told ~= picks.cursor then
        picks.told = picks.cursor
        reader.cursor(picks.cursor)
    end
end

-- The backlog's page has no line breaks: a row that ends before the others is a line's end.
local function follow_backlog(flags)
    if flags & BACKLOG == 0 then
        if backlog.up then reader.layout("backlog", nil) end
        backlog = { key = "" }
        return
    end
    if backlog.dirty == false then return end
    backlog.dirty = false
    local cells, key = {}, ""
    read(cells, BACKLOG_AT, 0, mem.u32(BASE + 40))
    for _, cell in ipairs(cells) do key = key .. cell.c end
    if key == backlog.key or key == "" then return end
    backlog.key = key
    local right = 0
    for _, cell in ipairs(cells) do
        if cell.box then right = math.max(right, cell.box[1] + cell.box[3]) end
    end
    local out = {}
    for i, cell in ipairs(cells) do
        local before = cells[i - 1]
        if before and before.box and cell.box and cell.box[2] ~= before.box[2] and
            before.box[1] + before.box[3] * 2 < right then
            out[#out + 1] = { c = "\n", box = false }
        end
        out[#out + 1] = cell
    end
    local text, glyphs = slice(out, 1, #out)
    if text == "" then return end
    reader.emit({ text = text, channel = "menu", window = "backlog" })
    reader.layout("backlog", { space = view, glyphs = glyphs })
    backlog.up = true
end

local changes = nil
reader.on_frame(function()
    if mem.u32(BASE) ~= MAGIC then return end
    local now, flags = mem.u32(BASE + 8), mem.u32(BASE + 20)
    if now ~= changes then
        changes = now
        view = { mem.u32(BASE + 12), mem.u32(BASE + 16) }
        read_page(flags)
        picks.dirty, backlog.dirty = true, true
    end
    follow_page(flags & CHOICE ~= 0)
    follow_picks(flags)
    follow_backlog(flags)
end)
