-- reader: title ペルソナ (Persona)
-- reader: reads Dialogue, speakers, narration in the message window and choices
-- reader: version Japanese PSP UMD ULJM-05422
-- reader: no hooks
-- The window stores the revealed page as rows of 32 font cells. A cell
-- numbers Shift-JIS pairs in rows of 192, including the unused trail bytes.
-- The message has one-based cells, the selection panel is zero-based.
-- Does not read menus, the opening quotation or movie subtitles.
if reader.build_id ~= "36F8B4A7" then error("Expected ULJM05422 build 36F8B4A7") end

local MESSAGE, OPTIONS = 0x08B786D0, 0x08B785B8
local function character(n)
    local lead = 0x81 + n // 192
    if lead >= 0xa0 then lead = lead + 0x40 end
    if lead > 0xfc then return "�" end
    return text.sjis(string.char(lead, 0x40 + n % 192))
end

local function rows(address, count, choice)
    local chars, glyphs, name = {}, {}, {}
    -- The green first row is a speaker. Its dialogue is inset half a cell.
    local named = not choice and mem.u32(0x08B78814) == 0xff00ff99
    local x = choice and 298 or (named and 54 or 47)
    local y = choice and (145 + (4 - count) * 11) or 204
    local step = choice and 22 or 18
    for row = 0, count - 1 do
        local raw = mem.read(address + row * 64, 64)
        for col = 0, 31 do
            local code = string.unpack("<I2", raw, 1 + col * 2)
            if code == 0 then break end
            if choice and col == 0 and row > 0 then
                chars[#chars + 1], glyphs[#glyphs + 1] = "\n", false
            end
            local ch = character(choice and code or code - 1)
            if named and row == 0 then
                name[#name + 1] = ch
            elseif ch ~= "　" or col > 0 then
                chars[#chars + 1] = ch
                glyphs[#glyphs + 1] = {x + 15 * col, y + row * step, 15, 17}
            end
        end
    end
    return table.concat(chars), {space = {480, 272}, glyphs = glyphs}, table.concat(name)
end

local last, answers, gap
local function close()
    if last then reader.layout("message", nil) end
    if answers then reader.layout("answers", nil); reader.cursor(nil) end
    last, answers, gap = nil, nil, 0
end
reader.on_state_loaded(function() last, answers, gap = nil, nil, 0 end)
reader.on_frame(function()
    local state = mem.u32(MESSAGE)
    local choice = state & 0x20000 ~= 0
    -- The game drops its wait bit two frames before it opens a choice.
    if not choice and state & 8 == 0 then
        gap = (gap or 0) + 1
        if gap > 2 then close() end
        return
    end
    gap = 0
    if not last then
        local line, layout, speaker = rows(MESSAGE + 0x3e, 3, false)
        if line == "" then return end
        reader.emit{window = "message", text = line, speaker = speaker}
        reader.layout("message", layout)
        last = line
    end
    if choice then
        local count = mem.u32(OPTIONS)
        if count < 1 or count > 4 then return end
        if not answers then
            local line, layout = rows(OPTIONS + 0x18, count, true)
            if line == "" then return end
            reader.emit{window = "answers", channel = "choice", text = line}
            reader.layout("answers", layout)
            answers = line
        end
        reader.cursor(mem.u32(OPTIONS + 4))
    elseif answers then
        reader.layout("answers", nil)
        reader.cursor(nil)
        answers = nil
    end
end)
