-- reader: no hooks
-- reader: title コープスパーティー ブラッドカバー リピーティッドフィアー (Corpse Party: Blood Covered Repeated Fear)
-- reader: reads Dialogue, narration, speakers, and choices
-- reader: version ULJM-05704
-- コープスパーティー ブラッドカバー リピーティッドフィアー (5pb./Team GrisGris, PSP, 2010),
-- ULJM-05704. EBOOT.BIN AFAE5C9E.
--
-- The program is not relocatable and its windows are objects at fixed places. One object lists
-- them, with a word for each that says whether it is open. The message window keeps the text typed
-- so far as Shift-JIS, with "/n" at the end of each row, and a word that says how far the typing is.
-- The name plate and the choice keep their texts as strings: a pointer and a length.

local BUILD = "AFAE5C9E"
if reader.build_id ~= BUILD then
    error("this profile is for Corpse Party Blood Covered Repeated Fear ULJM-05704 (EBOOT " ..
          BUILD .. "), the game is " .. tostring(reader.build_id))
end

-- One word for each window, 1 while it is open.
local OPEN = 0x08dc3624
local MESSAGE, CHOICE, NAME = OPEN + 4 * 2, OPEN + 4 * 3, OPEN + 4 * 4

local MESSAGE_TEXT = 0x08dc4998
local MESSAGE_STATE = 0x08dc4aa0 -- 0 empty, 1 about to type, 2 typing, 3 all there
local ALL_THERE = 3
local MESSAGE_BYTES = 0xf8       -- up to the window's next field

local NAME_STRING = 0x08dd68f8   -- pointer to the characters, then how many bytes
local CHOICE_STRINGS = { 0x08dcf3fc, 0x08dcf40c }
local CHOICE_CURSOR = 0x08dcf420 -- 0 or 1

-- The font is of one width: 14 pixels of the 480x272 screen, half of it for a one-byte character.
local CELL, HEIGHT = 14, 15
local LEFT, TOP, ROW = 59, 217, 16
local CHOICE_CENTRE, CHOICE_TOP, CHOICE_ROW = 240, 74, 18

-- What the player skips through is not read.
local SHOWN_FRAMES = 4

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

local function string_at(address)
    local pointer, length = mem.u32(address), mem.u32(address + 4)
    if not pointer or not length or pointer < 0x08800000 or pointer >= 0x0a000000 then return "" end
    if length == 0 or length > 256 then return "" end
    return mem.read(pointer, length) or ""
end

local SPACE = "\x81\x40"

-- The game spaces a word out for emphasis (歩　い　て). From four characters on, each apart from
-- the next by one space, the spaces are left out so that the word can be looked up.
local function spaced_out(row)
    local drop, i = {}, 1
    while i <= #row do
        local last = i
        while row[i] ~= SPACE and row[last + 1] == SPACE and row[last + 2] and row[last + 2] ~= SPACE
              and (row[last + 3] == SPACE or row[last + 3] == nil or last > i) do
            last = last + 2
        end
        if last - i >= 6 then
            for at = i + 1, last - 1, 2 do drop[at] = true end
        end
        i = last + 1
    end
    return drop
end

local function rows_of(raw)
    local rows, row = {}, {}
    local chars = sjis_chars(raw)
    local i = 1
    while i <= #chars do
        if chars[i] == "/" and chars[i + 1] == "n" then
            rows[#rows + 1] = row
            row = {}
            i = i + 2
        else
            row[#row + 1] = chars[i]
            i = i + 1
        end
    end
    if #row > 0 then rows[#rows + 1] = row end
    return rows
end

local function compose(raw)
    local b = reader.builder()
    local cells = {}
    for number, row in ipairs(rows_of(raw)) do
        local drop = spaced_out(row)
        local x, y = LEFT, TOP + (number - 1) * ROW
        local from, to = 1, #row
        while to >= from and (row[to] == SPACE or row[to] == " ") do to = to - 1 end
        while from <= to and (row[from] == SPACE or row[from] == " ") do
            x = x + CELL * #row[from] / 2
            from = from + 1
        end
        if to >= from and b:length() > 0 then
            b:add("\n")
            cells[#cells + 1] = false
        end
        for i = from, to do
            local width = CELL * #row[i] / 2
            if not drop[i] then
                b:add(text.sjis(row[i]))
                local blank = row[i] == SPACE or row[i] == " "
                cells[#cells + 1] = not blank and { x, y, width, HEIGHT }
            end
            x = x + width
        end
    end
    return b:text(), cells
end

local since          -- the frame the line was first all there
local reported = false
local shown = false

local function withdraw()
    if shown then
        reader.layout("message", nil)
        shown = false
    end
end

local function message(frame)
    if mem.u32(MESSAGE) ~= 1 or mem.u32(MESSAGE_STATE) ~= ALL_THERE then
        since, reported = nil, false
        withdraw()
        return
    end
    since = since or frame
    if reported or frame - since < SHOWN_FRAMES then return end
    reported = true
    local raw = mem.cstr(MESSAGE_TEXT, MESSAGE_BYTES) or ""
    local line, cells = compose(raw)
    if line == "" then return end
    local speaker = mem.u32(NAME) == 1 and text.sjis(string_at(NAME_STRING)) or ""
    reader.emit{ text = line, speaker = speaker, window = "message", id = text.hash(raw) }
    reader.layout("message", { space = { 480, 272 }, box = { 2, 210, 470, 62 }, glyphs = cells })
    shown = true
end

local answers        -- the answers that were reported
local cursor

local function choice()
    if mem.u32(CHOICE) ~= 1 then
        if answers then
            answers, cursor = nil, nil
            reader.layout("choice", nil)
            if reader.cursor then reader.cursor(nil) end
        end
        return
    end
    -- After the question over it: a message that comes later takes a choice away.
    if since and not reported then return end
    if not answers then
        local rows, cells = {}, {}
        for number, address in ipairs(CHOICE_STRINGS) do
            local raw = string_at(address)
            if raw == "" then return end
            local x = CHOICE_CENTRE - #raw * CELL / 4
            if number > 1 then cells[#cells + 1] = false end
            for _, c in ipairs(sjis_chars(raw)) do
                local width = CELL * #c / 2
                cells[#cells + 1] = { x, CHOICE_TOP + (number - 1) * CHOICE_ROW, width, HEIGHT }
                x = x + width
            end
            rows[number] = text.sjis(raw)
        end
        answers = table.concat(rows, "\n")
        reader.emit{ text = answers, channel = "choice", window = "choice", id = text.hash(answers) }
        reader.layout("choice", { space = { 480, 272 }, box = { 138, 62, 203, 56 }, glyphs = cells })
    end
    local now = mem.u32(CHOICE_CURSOR)
    if now ~= cursor and reader.cursor then
        cursor = now
        reader.cursor(now)
    end
end

reader.on_frame(function(frame)
    message(frame)
    choice()
end)

reader.on_state_loaded(function()
    since, reported, shown = nil, false, false
    answers, cursor = nil, nil
end)
