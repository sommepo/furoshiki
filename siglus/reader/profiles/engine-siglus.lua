-- reader: no hooks
-- reader: console siglus
-- reader: engine siglus
-- reader: modules SIGLUS
-- reader: reads Dialogue, speakers, narration, ruby, choices and the backlog
--
-- Every SiglusEngine game played in the Siglus core. A game with no script of its own is read by
-- this one, as the core names the engine as the game's module; a game's own script asks for it with
-- "-- reader: uses siglus". Written with Tsuki no Kanata de Aimashou (2019).
--
-- The core has no processor: the engine writes the strings that are on the screen, with each
-- character's place in the picture, into a block that the core shows as its memory
-- (siglus/reader/engine/src/block.rs, from 0x10000000), and this script reads it once a frame.
--
-- A message window's text is the story. An answer is an item of the engine's own choice lists.
-- A string that a game's script draws by itself is a menu's, a button's or a note's: only a
-- sentence among them is read. A picture made of characters from the game's sheets is a message of a
-- chat on a phone, which is part of the story.

local BASE = 0x10000000
local MAGIC = 0x54544753
local SOURCE_AT, SPEAKER_AT, PLACES_AT = 64, 128, 256
local TEXT_AT = PLACES_AT + 1024 * 8
local RUBY_AT, RUBY = TEXT_AT + 4096, 64
local MESSAGE, CHOICE, BACKLOG, PICTURE = 0, 1, 2, 4
-- What a skip runs through is not read: a line counts once it has stayed this many frames.
local SETTLE = 6
-- A line that stops for a click before its end: nothing new appears for this many frames.
local PAUSED = 40

local view = { 1920, 1080 }
local serial = nil
local shown = {}   -- window name -> { text, places, frames, still, waiting, sent }
local order = {}   -- the names of the windows, in the order of the block
local sent = nil   -- the story's line sent last
local chat = {}    -- the chat's messages sent before: a phone shows the older ones again

local function strings()
    local found = {}
    local size, first = mem.u32(BASE + 24), mem.u32(BASE + 28)
    for i = 0, mem.u32(BASE + 20) - 1 do
        local at = first + i * size
        local count, bytes = mem.u32(at + 8), mem.u32(at + 12)
        found[#found + 1] = {
            at = at, kind = mem.u32(at), row = mem.u32(at + 4), waiting = mem.u32(at + 16),
            source = mem.cstr(at + SOURCE_AT, 64) or "", speaker = mem.cstr(at + SPEAKER_AT, 128) or "",
            text = mem.read(at + TEXT_AT, bytes) or "", places = mem.read(at + PLACES_AT, count * 8) or "",
        }
    end
    return found
end

local function rubies(string)
    local found = {}
    for i = 0, mem.u32(string.at + 20) - 1 do
        local at = string.at + RUBY_AT + i * RUBY
        local over = mem.u32(at)
        found[#found + 1] = { over & 0xFFFF, over >> 16, mem.cstr(at + 4, RUBY - 4) or "" }
    end
    return found
end

local function glyphs(places)
    local boxes = {}
    for at = 1, #places, 8 do
        local x, y, w, h = string.unpack("<i2i2i2i2", places, at)
        boxes[#boxes + 1] = w > 0 and { x, y, w, h } or false
    end
    return boxes
end

local function japanese(text)
    for _, c in utf8.codes(text) do
        if (c >= 0x3041 and c <= 0x30FA) or (c >= 0x3400 and c <= 0x9FFF) then return true end
    end
    return false
end

-- A word on a button would take the click that presses it.
local function is_sentence(text)
    text = text:gsub("[%s]+$", "")
    if utf8.len(text) == nil or utf8.len(text) < 5 or not japanese(text) then return false end
    local last = text:sub(utf8.offset(text, -1))
    return last == "。" or last == "？" or last == "！" or last == "?" or last == "!" or last == "」"
end

-- A speaker's name without the brackets that some games put around it.
local function name_of(text)
    return (text:gsub("^【(.*)】$", "%1"))
end

-- What each string is to a reader, by the name of its window.
local function sort_out(found)
    local windows, keys, choice = {}, {}, {}
    local backlog, story = false, false
    for _, string in ipairs(found) do
        if string.kind == BACKLOG then backlog = true end
        if string.kind == MESSAGE then story = true end
    end
    for _, string in ipairs(found) do
        local window
        if string.kind == CHOICE then
            choice[#choice + 1] = string
        elseif backlog then
            -- The backlog lies over the message window.
            if string.kind == BACKLOG then window = { channel = "menu" } end
        elseif string.kind == MESSAGE then
            window = { story = true }
        elseif string.kind == PICTURE then
            if japanese(string.text) then window = { chat = true } end
        elseif not story and is_sentence(string.text) then
            window = { channel = "menu" }
        end
        if window then
            window.string = string
            windows[string.source] = window
            keys[#keys + 1] = string.source
        end
    end
    if #choice > 0 and not backlog then
        local text, places, waiting = {}, {}, 0
        for _, string in ipairs(choice) do
            text[#text + 1], places[#places + 1] = string.text, string.places
            waiting = waiting + string.waiting
        end
        windows.choice = { channel = "choice", string = {
            text = table.concat(text, "\n"), places = table.concat(places, ("\0"):rep(8)), waiting = waiting,
        } }
        keys[#keys + 1] = "choice"
    end
    return windows, keys
end

local function follow(windows, keys)
    for _, key in ipairs(order) do
        if not windows[key] then
            if shown[key].placed then reader.layout(key, nil) end
            shown[key] = nil
        end
    end
    order = keys
    for _, key in ipairs(order) do
        local window = windows[key]
        local now, before = window.string, shown[key]
        -- A message grows as its characters appear, and stays the same one.
        if not before or now.text:sub(1, #before.text) ~= before.text then
            if before and before.placed then reader.layout(key, nil) end
            before = { frames = 0, still = 0 }
            shown[key] = before
        elseif before.text ~= now.text then
            before.frames, before.sent = 0, false
        end
        if before.waiting ~= now.waiting then before.still = 0 end
        before.window, before.waiting, before.text = window, now.waiting, now.text
        if before.places ~= now.places then
            before.places = now.places
            before.moved = true
        end
    end
end

local function send(key, line)
    local now = line.window.string
    if line.window.story then
        -- The line comes back after a menu, or when the window was hidden.
        local mark = now.speaker .. "\n" .. now.text
        if sent ~= mark then
            local speaker = name_of(now.speaker)
            reader.emit({ text = now.text, speaker = speaker ~= "" and speaker or nil, ruby = rubies(now), window = key })
            sent = mark
        end
    elseif line.window.chat then
        -- An older message can be looked up again, and is not counted twice.
        reader.emit({ text = now.text, channel = chat[now.text] and "menu" or nil, window = key })
        chat[now.text] = true
    else
        reader.emit({ text = now.text, channel = line.window.channel, window = key })
    end
    line.sent = true
end

reader.on_frame(function()
    if mem.u32(BASE) ~= MAGIC then return end
    local now = mem.u32(BASE + 8)
    if now ~= serial then
        serial = now
        view = { mem.u32(BASE + 12), mem.u32(BASE + 16) }
        follow(sort_out(strings()))
    end
    for _, key in ipairs(order) do
        local line = shown[key]
        line.frames, line.still = line.frames + 1, line.still + 1
        if not line.sent and line.frames >= SETTLE and (line.waiting == 0 or line.still >= PAUSED) then send(key, line) end
        if line.sent and line.moved then
            line.moved = false
            line.placed = true
            reader.layout(key, { space = view, glyphs = glyphs(line.places) })
        end
    end
end)
