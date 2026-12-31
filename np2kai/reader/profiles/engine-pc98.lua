-- reader: no hooks
-- reader: console pc98
-- reader: engine pc98
-- reader: modules PC98
-- reader: reads Dialogue, speakers and narration drawn with the PC-98's own font
--
-- Every PC-98 game played in the PC-98 core. A game with no script of its own is read by this one, as
-- the core names the machine as the game's module; a game's own script asks for it with
-- "-- reader: uses pc98". Written with YU-NO, Rance 1 to 3, Desire and five
-- more in English, and with Isaku, Doukyuusei, Pia Carrot,
-- YU-NO and Giten Megami Tensei in Japanese.
--
-- The core finds the characters on both of the machine's screens and shows them, each with its place,
-- as a block of memory (np2kai/reader/core/text_screen.cpp, from 0x10000000). This script puts them
-- together: characters beside each other are a line, lines under each other are a block, and each
-- block is a window. A block is the story when it reads like sentences. Any other is a menu, which is
-- not read: a word there would take the click that chooses it.
--
-- Not read: letters that a game draws from pictures of its own, and what a picture's dots happen to
-- look like (single thin letters on the edge of a frame).

local BASE = 0x10000000
local MAGIC = 0x54383950
local CELL = 20
-- A block counts once nothing was added to it for this many frames: sooner where it ends a sentence.
local ENDED, OPEN = 20, 45
-- Cells further apart than this belong to different columns.
local COLUMN = 40
-- Rows shorter than this do not run full.
local ROW = 200

local serial = nil
local blocks = {} -- window name -> { text, lines, frames, pieces, sent, story }
local order = {}  -- the windows' names, from the top of the screen
local last = nil  -- the story's text sent last

local function set(characters)
    local found = {}
    for _, c in utf8.codes(characters) do found[c] = true end
    return found
end
local ENDINGS = set("。」』）！？…―♪】．.!?\"”)")
local CURSORS = set("▼▽")
-- A name is not one of these before the speech: 彼は「…」
local PARTICLES = set("はがともにをのでへ、。")
local SPEECH, SPEECH_END = 0x300C, 0x300D
-- A name in brackets before the speech: ［名前］：… and 【名前】…
local NAME_ENDS = { [0xFF3B] = 0xFF3D, [0x3010] = 0x3011 }
local MOST_NAME = 14
local OPENINGS = set("「『（“【")

local function japanese(c)
    return (c >= 0x3041 and c <= 0x30FE) or (c >= 0x3400 and c <= 0x9FFF) or (c >= 0xFF66 and c <= 0xFF9D) or c == 0x3005
end

local function letter(c)
    return (c >= 0x30 and c <= 0x39) or (c >= 0x41 and c <= 0x5A) or (c >= 0x61 and c <= 0x7A) or
        (c >= 0xFF10 and c <= 0xFF19) or (c >= 0xFF21 and c <= 0xFF3A) or (c >= 0xFF41 and c <= 0xFF5A)
end

local function narrow(c)
    return c < 0x80 or (c >= 0xFF61 and c <= 0xFF9F)
end

local function cells()
    local count = mem.u32(BASE + 20)
    local found = {}
    for from = 0, count - 1, 200 do
        local size = math.min(200, count - from) * CELL
        local data = mem.read(BASE + 64 + from * CELL, size) or ""
        for at = 1, #data - CELL + 1, CELL do
            local x, y, w, h, c = string.unpack("<i2i2i2i2I4", data, at)
            if not CURSORS[c] then found[#found + 1] = { x = x, y = y, w = w, h = h, c = c } end
        end
    end
    table.sort(found, function(a, b)
        if a.y ~= b.y then return a.y < b.y end
        return a.x < b.x
    end)
    return found
end

-- Whether a line is text: a word, and not a stroke of the picture that looks like a letter.
local function is_text(line)
    local words, letters = 0, 0
    for _, cell in ipairs(line) do
        if japanese(cell.c) then words = words + 1 end
        if letter(cell.c) then letters = letters + 1 end
    end
    return words > 0 or letters > 1 or (letters == 1 and #line == 1 and line[1].w > 8)
end

-- The function keys' names, which MS-DOS writes at the bottom of the screen.
local function is_key_row(line)
    return line[1].y >= 380 and #line > 8 and line[1].c == 0x43 and line[2].c == 0x31 and line[3].c == 0x43 and line[4].c == 0x55
end

-- Takes strokes of the picture off a line's two ends: thin marks with a gap before the text.
local function trimmed(line)
    local function stroke(cell) return cell.c < 0x80 and not letter(cell.c) end
    local first, last = 1, #line
    for i = 1, #line - 1 do
        if not stroke(line[i]) then break end
        if line[i + 1].x - line[i].x - line[i].w >= 8 then first = i + 1 end
    end
    for i = #line, first + 1, -1 do
        if not stroke(line[i]) then break end
        if line[i].x - line[i - 1].x - line[i - 1].w >= 8 then last = i - 1 end
    end
    return { table.unpack(line, first, last) }
end

local function lines_of(found)
    local lines, line = {}, nil
    local function close()
        line = line and trimmed(line)
        if line and is_text(line) and not is_key_row(line) then lines[#lines + 1] = line end
        line = nil
    end
    for _, cell in ipairs(found) do
        local before = line and line[#line]
        if not before or before.y ~= cell.y or cell.x - before.x - before.w > COLUMN then
            close()
            line = {}
        end
        line[#line + 1] = cell
    end
    close()
    return lines
end

-- Lines under each other that begin at about the same place.
local function group(lines)
    local groups = {}
    for _, line in ipairs(lines) do
        local first, best = line[1], nil
        for _, block in ipairs(groups) do
            local above = block[#block][1]
            local step = first.y - above.y
            if step > 0 and step <= above.h * 2 and math.abs(first.x - block[1][1].x) <= COLUMN then best = block end
        end
        if best then best[#best + 1] = line else groups[#groups + 1] = { line } end
    end
    return groups
end

local function text_of(line)
    local codes = {}
    for _, cell in ipairs(line) do codes[#codes + 1] = utf8.char(cell.c) end
    return table.concat(codes)
end

-- The table of kana that a name is typed with, or a program's notice of its own when it starts.
local function is_notice(block)
    for _, line in ipairs(block) do
        local text = text_of(line)
        if text:find("あいうえお", 1, true) or text:find("アイウエオ", 1, true) or text:lower():find("copyright", 1, true)
            or text:find("HIMEM", 1, true) then return true end
    end
    return false
end

-- A block that reads like sentences, and not like a list.
local function is_story(block)
    if is_notice(block) then return false end
    local longest, ends = 0, false
    for _, line in ipairs(block) do
        local length = 0
        for i, cell in ipairs(line) do
            length = length + (narrow(cell.c) and 1 or 2)
            if ENDINGS[cell.c] and (i > 1 or cell.c == 0x2026) then ends = true end
        end
        longest = math.max(longest, length)
    end
    return longest >= 40 or (ends and longest >= 4)
end

-- The characters of a block that were not sent yet, with the spaces and the line breaks between them.
local function characters(block)
    local out, widest = {}, 0
    for _, line in ipairs(block.lines) do widest = math.max(widest, line[#line].x + line[#line].w) end
    local first, skip = math.max(block.sent, 1), block.sent_to
    if block.sent > 0 and skip >= #block.lines[first] then first, skip = first + 1, 0 end
    for i = first, #block.lines do
        local line = block.lines[i]
        local above = i > first and block.lines[i - 1] or nil
        if above then
            local tail = above[#above]
            -- A row that ran full goes on in the next one.
            if widest - line[1].x >= ROW and tail.x + tail.w >= widest - COLUMN - 24 and not OPENINGS[line[1].c] then
                if tail.c < 0x80 and line[1].c < 0x80 then out[#out + 1] = { c = 0x20 } end
            else
                out[#out + 1] = { c = 0x0A }
            end
        end
        for j = i == first and skip + 1 or 1, #line do
            local cell = line[j]
            local before = #out > 0 and j > 1 and line[j - 1] or nil
            if before and cell.x - before.x - before.w >= 5 then
                out[#out + 1] = { c = (narrow(before.c) or narrow(cell.c)) and 0x20 or 0x3000 }
            end
            out[#out + 1] = cell
        end
    end
    return out
end

-- A first row that is only a name with a colon: 名前：. The rows under it can move up while it stays.
local function label_of(lines)
    local line = lines[1]
    local size = #line
    if #lines < 2 or size < 2 or size > MOST_NAME or line[size].c ~= 0xFF1A then return nil end
    local rest = { table.unpack(lines, 2) }
    if not is_story(rest) then return nil end
    return text_of({ table.unpack(line, 1, size - 1) }), rest
end

-- ［名前］：… or 【名前】…: where the name begins and ends, and where the speech begins, or nil.
local function bracketed(run)
    local closing = run[1] and NAME_ENDS[run[1].c]
    if not closing then return nil end
    for i = 3, math.min(#run, MOST_NAME + 2) do
        if run[i].c == 0x0A then return nil end
        if run[i].c == closing then
            local at = i + 1
            while run[at] and (run[at].c == 0xFF1A or run[at].c == 0x0A or run[at].c == 0x3000) do at = at + 1 end
            if not run[at] then return nil end
            return 2, i - 1, at
        end
    end
    return nil
end

-- 「…」 with a name before it: how many characters the name has, or nil.
local function speaker_of(run)
    if not run[1] or run[#run].c ~= SPEECH_END then return nil end
    for i = 2, math.min(#run, 11) do
        if run[i].c == SPEECH then
            local name = run[i - 1].c == 0x0A and i - 2 or i - 1
            if name < 1 or PARTICLES[run[name].c] then return nil end
            for j = i + 1, #run - 1 do
                if run[j].c == SPEECH_END then return nil end
            end
            return name, i
        end
    end
    return nil
end

local function send(name, block)
    local run = characters(block)
    local speaker, first = block.label, 1
    if not speaker then
        local from, to, at = bracketed(run)
        if not from then
            from = 1
            to, at = speaker_of(run)
        end
        if to then
            local codes = {}
            for i = from, to do codes[#codes + 1] = utf8.char(run[i].c) end
            speaker, first = table.concat(codes), at
        end
    end
    local codes, glyphs = {}, {}
    for i = first, #run do
        local cell = run[i]
        codes[#codes + 1] = utf8.char(cell.c)
        glyphs[#glyphs + 1] = cell.x and { cell.x, cell.y, cell.w, cell.h } or false
    end
    local text = table.concat(codes)
    local window = #block.pieces == 0 and name or name .. "-" .. (#block.pieces + 1)
    if last ~= text then
        -- The same line comes back after a menu, or when the window was hidden.
        reader.emit({ text = text, speaker = speaker, window = window })
        last = text
    end
    reader.layout(window, { space = { mem.u32(BASE + 12), mem.u32(BASE + 16) }, glyphs = glyphs })
    block.pieces[#block.pieces + 1] = window
    block.sent, block.sent_to = #block.lines, #block.lines[#block.lines]
end

local function close(block)
    for _, window in ipairs(block.pieces) do reader.layout(window, nil) end
end

local function same_lines(a, b, from, count)
    for i = 1, count do
        if a[from + i] ~= b[i] then return false end
    end
    return true
end

-- How many of the block's lines were read before: those that it had, or those that moved up. The last
-- of them may have grown.
local function kept(before, texts)
    local count = before.sent
    if count == 0 then return 0, true end
    if #texts >= count and same_lines(before.texts, texts, 0, count - 1) and
        texts[count]:sub(1, #before.texts[count]) == before.texts[count] then
        return count, true
    end
    for up = 1, before.sent - 1 do
        count = before.sent - up
        if #texts > count and same_lines(before.texts, texts, up, count) then return count, false end
    end
    return 0, false
end

local function follow(groups)
    local now, names = {}, {}
    for _, lines in ipairs(groups) do
        local label, rest = label_of(lines)
        lines = rest or lines
        local name = "text-" .. lines[1][1].x .. "-" .. lines[1][1].y
        local texts = {}
        for i, line in ipairs(lines) do texts[i] = text_of(line) end
        local before = blocks[name]
        local whole = table.concat(texts, "\n")
        if before and before.whole == whole and before.label == label then
            now[name] = before
        else
            local block = { lines = lines, texts = texts, whole = whole, frames = 0, sent = 0, sent_to = 0, pieces = {}, story = is_story(lines), label = label }
            if before then
                local count, still = 0, true
                if before.label == label then count, still = kept(before, texts) end
                if count > 0 and before.story then
                    block.sent, block.sent_to, block.story = count, before.sent_to, true
                end
                if count > 0 and still and before.story then
                    block.pieces = before.pieces
                else
                    close(before)
                end
            end
            now[name] = block
        end
        names[#names + 1] = name
    end
    for _, name in ipairs(order) do
        if not now[name] then close(blocks[name]) end
    end
    blocks, order = now, names
end

reader.on_frame(function()
    if mem.u32(BASE) ~= MAGIC then return end
    local now = mem.u32(BASE + 8)
    if now ~= serial then
        serial = now
        follow(group(lines_of(cells())))
    end
    for _, name in ipairs(order) do
        local block = blocks[name]
        block.frames = block.frames + 1
        local line = block.lines[#block.lines]
        if block.story and (block.sent < #block.lines or block.sent_to < #line) then
            if block.frames >= (ENDINGS[line[#line].c] and ENDED or OPEN) then send(name, block) end
        end
    end
end)
