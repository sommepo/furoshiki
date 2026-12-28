-- reader: no hooks
-- reader: touch press
-- reader: title コープスパーティー Book of Shadows (Corpse Party: Book of Shadows)
-- reader: reads Dialogue, narration, speakers, and choices
-- reader: version ULJM-05909
-- コープスパーティー Book of Shadows (5pb./Team GrisGris, PSP, 2011), ULJM-05909.
-- EBOOT.BIN 3F80672D.
--
-- The game's engine is the one STEINS;GATE for the PSP has (ULJM05887.lua). The line on screen is
-- kept as Shift-JIS, with the speaker as 【name】 in front and commands that begin with a percent
-- sign. A table of what was drawn has the code and the rectangle of each character: two parts of
-- it are used in turn for the lines, a third has the answers of a choice.

local BUILD = "3F80672D"
if reader.build_id ~= BUILD then
    error("this profile is for Corpse Party Book of Shadows ULJM-05909 (EBOOT " .. BUILD ..
          "), the game is " .. tostring(reader.build_id))
end

-- Data of the program (it is not relocatable).
local LINE = 0x089852e2
local LINE_BYTES = 1024
local STATE = 0x0898463c   -- lowest byte: 0 while the line is typed out, 1 when it is all there
local WINDOW = 0x08984538  -- 0x101 while the window is on screen: 0x100 is off when the player has
                           -- hidden it, 1 is off under the menu and the message log
local DRAWN = 0x0913c64e
local RECORD = 88          -- the character's code first, its rectangle (left, top, right, bottom) at +64
local LISTS = { DRAWN + 704 * RECORD, DRAWN + 960 * RECORD }

-- What the name plate shows for each speaker of the script: 【name】, a zero, the plate's text, a
-- zero. An unknown speaker has ？？？ there and a ghost can have an empty one.
local PLATES, PLATES_BYTES = 0x09c0f502, 0xea6

-- The choice: 1 while it is up, its box, whether an answer is lit, which one, how many there are,
-- and for each answer the number of its first record and how many characters it has.
local CHOICE = 0x08984650
local CHOICE_BOX = CHOICE + 0x0e -- left, top, width, height, four bytes apart
local CHOICE_LIT, CHOICE_CURSOR, CHOICE_COUNT = CHOICE + 0x20, CHOICE + 0x22, CHOICE + 0x24
local ANSWERS, ANSWER_BYTES, MOST_ANSWERS = CHOICE + 0x38, 16, 8

-- What the player skips through is not read.
local SHOWN_FRAMES = 4
-- How long the places are waited for before a line goes out without them.
local PLACES_FRAMES = 30

-- The game writes its long dash with two codes that are box-drawing characters elsewhere.
local DASH = { ["\x84\xa5"] = "―", ["\x84\xa7"] = "―" }
local OPEN_NAME, CLOSE_NAME = "\x81\x79", "\x81\x7a" -- 【 】
local NARRATES = "\x82\x6d" -- Ｎ after a name: the character's thoughts
local UNKNOWN = "\x81\x48"  -- ？ after a name: the player does not know who it is yet
local SPACE = "\x81\x40"

local function sjis_chars(raw)
    local out, i = {}, 1
    while i <= #raw do
        local b = raw:byte(i)
        local n = ((b >= 0x81 and b <= 0x9f) or (b >= 0xe0 and b <= 0xfc)) and 2 or 1
        out[#out + 1] = raw:sub(i, i + n - 1)
        i = i + n
    end
    return out
end

local function plate(name)
    local table_text = mem.read(PLATES, PLATES_BYTES)
    if table_text then
        local key = OPEN_NAME .. name .. CLOSE_NAME .. "\0"
        local _, last = table_text:find(key, 1, true)
        local ends = last and table_text:find("\0", last + 1, true)
        if ends then return text.sjis(table_text:sub(last + 1, ends - 1)) end
    end
    if #name > 2 and name:sub(-2) == NARRATES then name = name:sub(1, -3) end
    if #name > 2 and name:sub(-2) == UNKNOWN then return "？？？" end
    return text.sjis(name)
end

-- The speaker, and the characters of the line with "\n" where the script begins a new row.
local function parse(raw)
    local speaker = ""
    if raw:sub(1, 2) == OPEN_NAME then
        local close = raw:find(CLOSE_NAME, 3, true)
        if close then
            speaker = plate(raw:sub(3, close - 1))
            raw = raw:sub(close + 2)
        end
    end
    local chars, body = sjis_chars(raw), {}
    local i = 1
    while i <= #chars do
        local c = chars[i]
        if c == "%" then
            local command = chars[i + 1]
            i = i + 2
            while chars[i] and chars[i]:match("^%d$") do i = i + 1 end
            if command == "N" and #body > 0 then body[#body + 1] = "\n" end
        else
            body[#body + 1] = c
            i = i + 1
        end
    end
    while body[#body] == "\n" or body[#body] == SPACE do body[#body] = nil end
    return speaker, body
end

-- The places from one list, or nil when it has another line.
local function places_in(list, body)
    local count = #body + 24
    local raw = mem.read(list, count * RECORD)
    if not raw or #raw < count * RECORD then return nil end
    local cells, record = {}, 0
    for n, c in ipairs(body) do
        if c == "\n" then
            cells[n] = false
        else
            while record < count and raw:byte(record * RECORD + 1) == 0x25 do record = record + 1 end
            if record >= count then return nil end
            local at = record * RECORD
            if raw:sub(at + 1, at + #c) ~= c then return nil end
            local left, top, right, bottom = string.unpack("<I2I2I2I2", raw, at + 65)
            if right <= left or bottom <= top or right > 480 or bottom > 272 then return nil end
            cells[n] = c ~= SPACE and { left, top, right - left, bottom - top }
            record = record + 1
        end
    end
    -- A character's rectangle can reach into the next one: it ends where that begins.
    for n = 1, #cells - 1 do
        local cell, after = cells[n], cells[n + 1]
        if cell and after and after[2] == cell[2] and after[1] > cell[1] then
            cell[3] = math.min(cell[3], after[1] - cell[1])
        end
    end
    return cells
end

-- Every answer's characters and places, or nil while they are not all drawn.
local function read_answers()
    local count = mem.u16(CHOICE_COUNT) or 0
    if count < 1 or count > MOST_ANSWERS then return nil end
    local rows, cells = {}, {}
    for number = 1, count do
        local at = ANSWERS + (number - 1) * ANSWER_BYTES
        local first, length = mem.u16(at), mem.u16(at + 2)
        if not first or not length or length < 1 or length > 40 then return nil end
        local raw = mem.read(DRAWN + first * RECORD, length * RECORD)
        if not raw or #raw < length * RECORD then return nil end
        local row = {}
        if number > 1 then cells[#cells + 1] = false end
        for n = 0, length - 1 do
            local b0 = raw:byte(n * RECORD + 1)
            if b0 == 0xff then return nil end
            local two = (b0 >= 0x81 and b0 <= 0x9f) or b0 >= 0xe0
            local c = raw:sub(n * RECORD + 1, n * RECORD + (two and 2 or 1))
            local left, top, right, bottom = string.unpack("<I2I2I2I2", raw, n * RECORD + 65)
            if right > 480 or bottom > 272 then return nil end
            row[#row + 1] = DASH[c] or text.sjis(c)
            cells[#cells + 1] = right > left and { left, top, right - left, bottom - top }
        end
        rows[number] = table.concat(row)
    end
    return table.concat(rows, "\n"), cells
end

local function places(body)
    for _, list in ipairs(LISTS) do
        local cells = places_in(list, body)
        if cells then return cells end
    end
    return nil
end

local since            -- the frame the line was first all there
local reported = false
local cells
local under            -- the places of the line reported last, for the choice that opens over it
local shown = false

local function withdraw()
    if shown then
        reader.layout("message", nil)
        shown = false
    end
end

local choosing         -- the answers that were reported
local offered = false  -- whether they can be pointed at now
local cursor

local function choice(visible)
    local up = mem.u8(CHOICE) == 1
    if not up or not visible then
        if offered then
            reader.layout("choice", nil)
            if reader.cursor then reader.cursor(nil) end
            offered, cursor = false, nil
        end
        if not up then choosing = nil end
        return
    end
    if not offered then
        local answers, spots = read_answers()
        if not answers then return end
        -- A choice that comes back from under the menu is not a new one.
        if answers ~= choosing then
            reader.emit{ text = answers, channel = "choice", window = "choice", id = text.hash(answers) }
        end
        choosing, offered = answers, true
        reader.layout("choice", { space = { 480, 272 }, glyphs = spots,
                                  box = { mem.u16(CHOICE_BOX), mem.u16(CHOICE_BOX + 4),
                                          mem.u16(CHOICE_BOX + 8), mem.u16(CHOICE_BOX + 12) } })
    end
    local now = mem.u16(CHOICE_LIT) == 1 and mem.u16(CHOICE_CURSOR) or -1
    if now ~= cursor and reader.cursor then
        cursor = now
        reader.cursor(now)
    end
end

local function message(frame)
    local state, window = mem.u32(STATE), mem.u32(WINDOW)
    if not state or not window then return end
    -- Under a choice the state is that of a line being typed and the line's first byte is cleared,
    -- with the line still on screen.
    if state & 0xff ~= 1 then
        since, reported = nil, false
        if mem.u8(CHOICE) == 1 then
            cells = under
        else
            cells = nil
            withdraw()
            return
        end
    end
    if window & 0x101 ~= 0x101 then
        withdraw()
        return
    end
    if state & 0xff == 1 then since = since or frame end
    if since and not reported and frame - since >= SHOWN_FRAMES then
        local raw = mem.cstr(LINE, LINE_BYTES) or ""
        local speaker, body = parse(raw)
        if #body == 0 then
            reported = true
            return
        end
        cells = places(body)
        if not cells and frame - since < PLACES_FRAMES then return end
        reported = true
        local b = reader.builder()
        for _, c in ipairs(body) do b:add(c == "\n" and c or DASH[c] or text.sjis(c)) end
        reader.emit{ text = b:text(), speaker = speaker, window = "message", id = text.hash(raw) }
        under = cells
    end
    if cells and not shown then
        reader.layout("message", { space = { 480, 272 }, box = { 0, 200, 480, 72 }, glyphs = cells })
        shown = true
    end
end

reader.on_frame(function(frame)
    message(frame)
    -- After the line under it: a line that comes later takes a choice away.
    choice(mem.u32(WINDOW) & 0x101 == 0x101 and (reported or not since))
end)

reader.on_state_loaded(function()
    since, reported, cells, under, shown = nil, false, nil, nil, false
    choosing, offered, cursor = nil, false, nil
end)
