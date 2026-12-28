-- reader: no hooks
-- reader: title 機神咆吼デモンベイン (Demonbane)
-- reader: reads Dialogue, narration, speakers, furigana, and choices
-- reader: version SLPM-65491
-- reader: touch press
-- reader: buttons select triangle square cross l1 r1
-- Touch controls: SELECT opens the system menu (saving, loading), △ the options, □ turns auto
-- mode on and off, × hides the text, L1 opens the backlog, R1 held runs through the text.
--
-- 機神咆吼デモンベイン (Nitroplus / Digiturbo / Kadokawa Shoten, PS2, 2004), SLPM-65491.
-- Program AC5F56F2.
--
-- The game's script is tagged Shift-JIS text, decoded whole into memory. A message ends at a
-- blank line. <K> in it waits for a button, and what follows is added to the same page.
--   <R TEXT="reading">characters</R>   furigana
--   <VOICE NAME="speaker" ...>         the voice of the speech after it; the game draws no names
-- A message is read from the script, and the array of characters that the game draws from says
-- how much of it is on the screen. Each part up to a <K> is a line of its own.
--
-- Not read: the menus, the backlog, titles and words that are part of a picture or a film.

local BUILD = "AC5F56F2"
if reader.build_id ~= BUILD then
    error("this profile is for SLPM-65491 (program " .. BUILD .. "), the game is " ..
          tostring(reader.build_id))
end

local SCRIPT = 0x7c1980         -- what the game is doing (u8, below)
local FILE = SCRIPT + 0x42      -- the script file's name
local SOURCE = SCRIPT + 0xe0    -- its text
local READ_TO = 0x7d5a60        -- how far it has been read
local BEGIN = 0x7d5a64          -- where the message on the page begins
local WAITING, CHOOSING = 4, 10  -- for a button after a line, and for an answer
local DRAWS = { [1] = true, [3] = true, [4] = true, [6] = true, [7] = true, [8] = true }
-- The menus that open over a choice: the options, the system menu, and saving and loading.
local OVER_CHOICE = { [12] = true, [13] = true, [19] = true }

local TEXT = 0x7dd270
local TYPED = TEXT + 0xc        -- how many characters have been typed out
local CHARS = TEXT + 0x602      -- the page's characters
local CHAR_SIZE, CHAR_MAX = 0x10a, 300
local CHAR_END, CHAR_CODE = 5, 8 -- 1 where the page ends; the character's two bytes

local BOX = 0x202f48            -- the text window: its number, x, y, width, height, margins
local OPTIONS = 0x91eb80
local PLACE_OPTION = 0x2b

local PAD_ROUTINE = 0x202f38    -- the routine the controller goes to
local PAD_CHOICE = 0x138340     -- the one of a choice, set once its answers are up
local CHOICE = 0x7dc480         -- the number of answers; then for each: lit, x, y, its text
local ANSWER_SIZE, ANSWER_MAX = 0x7c, 5

local SPACE = { 640, 448 }
local PITCH, ROW = 22, 30       -- from character to character, and from row to row
local LEFT, TOP, HEIGHT = 8, 6, 26 -- where a character is drawn from its place
local SETTLED = 3               -- frames a line has stood before it is reported
local SOURCE_MAX = 8192

local INDENT = "\x81\x40"
local NEWLINE = "\r\n"
-- These do not begin a row: one of them stays at the end of a full row.
local HANGS = {}
for _, low in ipairs{ 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x76, 0x78, 0x6a,
                      0x70, 0x6c, 0x6e, 0x7e } do
    HANGS["\x81" .. string.char(low)] = true
end
local ENDS = { ["。"] = true, ["！"] = true, ["？"] = true, ["」"] = true, ["』"] = true,
               ["）"] = true, ["…"] = true, ["―"] = true }

-- Characters written with one byte are drawn at full width.
local function wide(byte)
    if byte == 0x20 then return INDENT end
    return utf8.char(0xff01 + byte - 0x21)
end

local function attribute(tag, name)
    local value = tag:upper():find("[%s\"]" .. name .. "%s*=%s*\"")
    if not value then return nil end
    return tag:match("\"([^\"]*)\"", value + 1)
end

-- "アル（通信）" is アル over the radio.
local function speaker_of(tag)
    local name = attribute(tag, "NAME")
    name = name and text.sjis(name) or ""
    name = name:gsub("（.-）", "")
    return name ~= "" and name or nil
end

-- The voice that stands before the message: the last one after the text before it. The rows of a
-- message are read from the end; a row of text ends the search.
local function voice_before(at)
    local size = math.min(at - SOURCE, 1024)
    if size <= 0 then return nil end
    local before = mem.read(at - size, size) or ""
    local rows = {}
    for row in before:gmatch("[^\r\n]+") do rows[#rows + 1] = row end
    for i = #rows, 1, -1 do
        local row = rows[i]:gsub("^[%s]+", "")
        if row:sub(1, 2) ~= "//" then
            local tag = nil
            for each in row:gmatch("<[^>]*>") do
                if each:sub(1, 6):upper() == "<VOICE" then tag = each end
            end
            if tag then return speaker_of(tag) end
            if row:gsub("<[^>]*>", ""):gsub("//.*", ""):find("%S") then return nil end
        end
    end
    return nil
end

-- The message in the script as the game puts it on the page. entries: { code = its bytes,
-- part = the number of <K> before it }; parts: the speaker of each; rubies: { first, last, reading }.
local function parse(raw, speaker)
    local entries, parts, rubies = {}, { { voice = speaker } }, {}
    local i, ruby = 1, nil
    -- Between the texts of a page (at its start and after a wait) the game carries out any tag
    -- and passes over blank lines. Inside a text a blank line or most tags end the message.
    local between = true
    while i <= #raw do
        local byte = raw:byte(i)
        if byte == 0x3c then
            local close = raw:find(">", i, true)
            if not close then break end
            local tag = raw:sub(i, close)
            local name = tag:match("^<(/?%a+)")
            name = name and name:upper() or ""
            i = close + 1
            if name == "K" or name == "WAIT" and not between then
                if name == "K" then parts[#parts + 1] = {} end
                between = true
                if raw:sub(i, i + 1) == NEWLINE then
                    entries[#entries + 1] = { code = NEWLINE, part = #parts }
                    i = i + 2
                end
            elseif name == "R" then
                between = false
                ruby = { first = #entries + 1, reading = text.sjis(attribute(tag, "TEXT") or "") }
            elseif name == "/R" then
                if ruby and #entries >= ruby.first then
                    ruby.last = #entries
                    rubies[#rubies + 1] = ruby
                end
                ruby = nil
            elseif name == "VOICE" then
                parts[#parts].voice = speaker_of(tag)
                if not between and raw:sub(i, i + 1) == NEWLINE then i = i + 2 end
            elseif not between and name ~= "SE" then
                break
            end
        elseif between and byte < 0x81 then
            i = byte == 0x2f and (raw:find("\n", i, true) or #raw) + 1 or i + 1
        elseif byte == 0x0d and raw:byte(i + 1) == 0x0a then
            if raw:sub(i + 2, i + 3) == NEWLINE then break end
            entries[#entries + 1] = { code = NEWLINE, part = #parts }
            i = i + 2
        elseif byte < 0x7f then
            if byte >= 0x20 then
                entries[#entries + 1] = { char = wide(byte), part = #parts }
            end
            i = i + 1
        else
            if i == #raw then break end
            between = false
            local code = raw:sub(i, i + 1)
            entries[#entries + 1] = { code = code, char = text.sjis(code), part = #parts }
            i = i + 2
            if raw:sub(i, i + 1) == "//" then i = raw:find("\r", i, true) or #raw + 1 end
        end
    end
    return entries, parts, rubies
end

-- Where the game draws each entry: x and y, as its own routine works them out.
local function place(entries, box)
    local number = mem.u8(box)
    local x0 = mem.u32(box + 4) + mem.u8(box + 0x14)
    local y = mem.u32(box + 8) + mem.u8(box + 0x15)
    local right = mem.u32(box + 4) + mem.u32(box + 0xc) - mem.u8(box + 0x16)
    if mem.u8(OPTIONS + PLACE_OPTION) == 2 then
        if number == 0 or number == 5 then y = y - 10 elseif number == 8 then y = y + 8 end
    end
    local x, i = x0, 1
    while i <= #entries do
        local each = entries[i]
        if each.code == NEWLINE then
            x, y = x0, y + ROW
        else
            each.x, each.y = x, y
            x = x + PITCH
            if x + PITCH >= right then
                local after = entries[i + 1]
                if after and after.code and HANGS[after.code] then
                    after.x, after.y = x, y
                    i = i + 1
                    after = entries[i + 1]
                end
                x = x0
                if not after or after.code ~= NEWLINE then y = y + ROW end
            end
        end
        i = i + 1
    end
end

local function cell(x, y) return { x + LEFT, y + TOP, PITCH, HEIGHT } end

-- One part of the page: its text, its cells and its furigana. The spaces that set a row in are
-- left out, and a row that the script broke inside a sentence is joined to the one before.
local function line_of(entries, rubies, part)
    local starts = {}
    for _, ruby in ipairs(rubies) do starts[ruby.first] = ruby end
    local b, glyphs = reader.builder(), {}
    local last, broken, begun = nil, false, false
    local i = 1
    while i <= #entries do
        local each = entries[i]
        if each.part == part then
            if each.code == NEWLINE then
                broken, begun = begun, false
            elseif each.code == INDENT and not begun then
                broken = broken and "set in"
            else
                if broken and (broken == "set in" or ENDS[last]) then
                    b:add("\n")
                    glyphs[#glyphs + 1] = false
                end
                broken, begun = false, true
                local ruby = starts[i]
                local to = ruby and ruby.last or i
                local run = {}
                for k = i, to do
                    if entries[k].char then
                        run[#run + 1] = entries[k].char
                        glyphs[#glyphs + 1] = cell(entries[k].x, entries[k].y)
                        last = entries[k].char
                    end
                end
                -- Dots beside the characters are stress, not a reading.
                if ruby and ruby.reading:gsub("・", "") ~= "" then
                    b:add_ruby(table.concat(run), ruby.reading)
                else
                    b:add(table.concat(run))
                end
                i = to
            end
        end
        i = i + 1
    end
    return b, glyphs
end

local function count(s, what)
    local n, at = 0, 1
    while true do
        local from, to = s:find(what, at, true)
        if not from then return n end
        n, at = n + 1, to + 1
    end
end

local page   -- { key, typed, option, lines = { { window, glyphs, shown } }, parts }
local choice -- { key, glyphs, shown, cursor }
local since  -- the frame the page has stood complete from

local function show_page(on)
    if not page then return end
    for _, line in ipairs(page.lines) do
        if line.shown ~= on then
            reader.layout(line.window, on and { space = SPACE, glyphs = line.glyphs } or nil)
            line.shown = on
        end
    end
end

local function drop_page()
    show_page(false)
    page, since = nil, nil
end

local function hide_choice()
    if choice and choice.shown then
        reader.layout("choice", nil)
        if reader.cursor then reader.cursor(nil) end
        choice.shown, choice.cursor = false, nil
    end
end

local function char_at(i) return CHARS + i * CHAR_SIZE end

-- Reads the parts that are new; moved: the windows have another place, so the older ones are
-- placed again.
local function read_page(key, typed, moved)
    local to = mem.u32(READ_TO)
    if to <= key or to - key > SOURCE_MAX then return end
    local entries, parts, rubies = parse(mem.read(key, to - key) or "", voice_before(key))
    -- The rows' ends after the last character may not be on the page yet.
    while #entries > typed and entries[#entries].code == NEWLINE do entries[#entries] = nil end
    if #entries == 0 or #entries > typed then return end
    local last = entries[#entries]
    if last.code and mem.read(char_at(#entries - 1) + CHAR_CODE, 2) ~= last.code then return end
    place(entries, mem.u32(BOX))

    local file = mem.cstr(FILE, 32) or ""
    local open, speaker = 0, nil
    for part = 1, #parts do
        local b, glyphs = line_of(entries, rubies, part)
        local body = b:text()
        if body ~= "" then
            -- A speech goes on after a <K> until its bracket is closed.
            speaker = parts[part].voice or (open > 0 and speaker or nil)
            open = open + count(body, "「") - count(body, "」")
            if part > page.parts then
                local window = "line" .. part
                reader.emit{ text = body, ruby = b:ruby(), speaker = speaker, window = window,
                             id = file .. ":" .. (key - SOURCE) .. ":" .. part }
                page.lines[#page.lines + 1] = { window = window, glyphs = glyphs, shown = false }
                page.parts = part
            elseif moved then
                for _, line in ipairs(page.lines) do
                    if line.window == "line" .. part then line.glyphs, line.shown = glyphs, false end
                end
            end
        end
    end
end

local function follow_page(frame, state)
    local box = mem.u32(BOX)
    local key = mem.u32(BEGIN)
    if key < SOURCE or key >= READ_TO or mem.u8(char_at(0) + CHAR_END) ~= 0 then
        drop_page()
        return
    end
    if not page or page.key ~= key then
        drop_page()
        page = { key = key, typed = 0, lines = {}, parts = 0 }
    end
    local typed = mem.u32(TYPED)
    if state == WAITING and typed ~= page.typed and typed > 0 and typed < CHAR_MAX and
       mem.u8(char_at(typed) + CHAR_END) ~= 0 then
        since = since or frame
        if frame - since >= SETTLED then
            page.typed, since = typed, nil
            read_page(key, typed)
        end
    else
        since = nil
    end
    -- The player can move the windows (4:3 or wide) while a line stands.
    local option = mem.u8(OPTIONS + PLACE_OPTION)
    if page.option ~= option then
        if page.option and page.typed > 0 then read_page(key, page.typed, true) end
        page.option = option
    end
    show_page(mem.u8(box + 2) ~= 0)
end

local function follow_choice()
    local number = mem.u8(CHOICE)
    if number == 0 or number > ANSWER_MAX or mem.u32(PAD_ROUTINE) ~= PAD_CHOICE then
        hide_choice()
        return
    end
    local answers, glyphs, cursor = {}, {}, -1
    for i = 0, number - 1 do
        local at = CHOICE + 4 + i * ANSWER_SIZE
        if mem.u8(at) ~= 0 then cursor = i end
        local raw = mem.cstr(at + 0x1a, 64) or ""
        local y = mem.u32(at + 8)
        local length = #raw // 2
        local x = (length % 2 == 0 and 309 or 298) - length // 2 * PITCH
        if i > 0 then glyphs[#glyphs + 1] = false end
        answers[#answers + 1] = text.sjis(raw)
        for k = 0, length - 1 do glyphs[#glyphs + 1] = cell(x + k * PITCH, y) end
    end
    local body = table.concat(answers, "\n")
    local key = (mem.cstr(FILE, 32) or "") .. ":" .. mem.u32(READ_TO) - SOURCE
    if not choice or choice.key ~= key then
        hide_choice()
        choice = { key = key, glyphs = glyphs, shown = false }
        reader.emit{ text = body, channel = "choice", window = "choice", id = "choice:" .. key }
    end
    if not choice.shown then
        reader.layout("choice", { space = SPACE, glyphs = choice.glyphs })
        choice.shown = true
    end
    if choice.cursor ~= cursor then
        choice.cursor = cursor
        if reader.cursor then reader.cursor(cursor) end
    end
end

reader.on_state_loaded(function()
    drop_page()
    hide_choice()
    choice = nil
end)

reader.on_frame(function(frame)
    local state = mem.u8(SCRIPT)
    if state == CHOOSING then
        drop_page()
        follow_choice()
        return
    end
    if choice then
        hide_choice()
        if not OVER_CHOICE[state] then choice = nil end
    end
    if DRAWS[state] then
        follow_page(frame, state)
    else
        since = nil
        show_page(false)
    end
end)
