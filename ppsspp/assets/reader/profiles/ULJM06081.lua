-- reader: title ペルソナ２ 罰 (Persona 2: Eternal Punishment)
-- reader: reads Story dialogue and speakers
-- reader: version Japanese PSP UMD ULJM-06081
-- reader: no hooks
-- Read the rendered rows, after the game has resolved its scenario-specific
-- character numbers. Does not read the title setup, movies or menus.
if reader.build_id ~= "035A66A5" then error("Expected ULJM06081 build 035A66A5") end

local WINDOW = 0x08D7DAB0
local function valid(p)
    return p and p >= 0x08800000 and p < 0x09ffffbc and p % 4 == 0
end

local function character(n)
    local lead = 0x81 + n // 192
    if lead >= 0xa0 then lead = lead + 0x40 end
    if lead > 0xfc then return "�" end
    return text.sjis(string.char(lead, 0x40 + n % 192))
end

local function page(row)
    local glyphs, lines, speaker = {}, {}, ""
    for _ = 1, 5 do
        if not valid(row) then break end
        local count = mem.u16(row + 8)
        if count == 0 then break end
        if count > 40 then return end
        local name = mem.u32(row + 0x3c) == 11
        local p = mem.u32(row + 0x1c)
        local chars, start = {}, #glyphs
        -- Each cell has three linked drawing records in reverse text order.
        -- The last of the three holds the main glyph, after the two shadows.
        for i = count, 1, -1 do
            for _ = 1, 2 do
                if not valid(p) then return end
                p = mem.u32(p)
            end
            if not valid(p) or mem.u8(p + 4) ~= 4 then return end
            chars[i] = character(mem.u16(p + 22))
            if not name then
                glyphs[start + i] = {mem.u16(p + 10), mem.u16(p + 12), mem.u16(p + 18), mem.u16(p + 20)}
            end
            p = mem.u32(p)
        end
        if name then speaker = table.concat(chars)
        else lines[#lines + 1] = table.concat(chars) end
        row = mem.u32(row)
    end
    if #glyphs > 0 then return table.concat(lines), speaker, glyphs end
end

local shown
reader.on_state_loaded(function() shown = nil end)
reader.on_frame(function()
    local w = mem.u32(WINDOW)
    -- Bit 6 appears at the input wait. The row list survives the transition.
    local ready = valid(w) and mem.u32(w + 0x18) == 0x44
    local pos = ready and mem.u32(w + 0x10)
    if shown and shown ~= pos then
        reader.layout("story", nil)
        shown = nil
    end
    if not ready or shown then return end
    local line, speaker, glyphs = page(mem.u32(w))
    if not line then return end
    reader.emit{window = "story", text = line, speaker = speaker}
    reader.layout("story", {space = {480, 272}, glyphs = glyphs})
    shown = pos
end)
