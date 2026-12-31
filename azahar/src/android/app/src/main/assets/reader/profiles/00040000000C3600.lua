-- reader: title ペルソナQ シャドウ オブ ザ ラビリンス (Persona Q: Shadow of the Labyrinth)
-- reader: reads Message window, including names and narration
-- reader: version Japanese cartridge CTR-P-AQQJ
-- reader: no hooks
-- Check the MSG1 archive loader before following the message manager.
if mem.u32(0x159A78) ~= 0xE92D4070 or mem.u32(0x159A90) ~= 0xEB001F71
    or mem.u32(0x159A98) ~= 0xEB0019FE or mem.u32(0x159ABC) ~= 0x3147534D then
    error("Expected the Japanese CTR-P-AQQJ build")
end

local FIRST_SLOT = 0x005F263C
local function valid(p)
    return p and p >= 0x08000000 and p < 0x09000000 and p % 4 == 0
end

-- The window points at the last row. Each row points to its first glyph,
-- and each glyph gives a Shift-JIS code and the proportional pen advance.
local function read_rows(row)
    if not valid(row) then return end
    row = mem.u32(row + 48)
    local chars, glyphs = {}, {}
    for _ = 1, 6 do
        if not valid(row) then break end
        local x, y = mem.f32(row + 8), mem.f32(row + 12)
        local height = mem.u16(row + 22)
        local count, p = mem.u32(row + 28), mem.u32(row + 32)
        if count > 64 or height > 40 or x < 0 or y < 0 or y >= 240 then return end
        for i = 1, count do
            if not valid(p) then return end
            local code, advance = mem.u16(p), mem.u16(p + 12)
            local bytes = code < 256 and string.char(code) or string.pack(">I2", code)
            if code ~= 0x8140 or i > 1 then
                chars[#chars + 1] = text.sjis(bytes)
                glyphs[#glyphs + 1] = {x, y, advance, height}
            end
            x, p = x + advance, mem.u32(p + 40)
        end
        row = mem.u32(row + 44)
    end
    if #chars > 0 then return table.concat(chars), glyphs end
end

-- The manager allocates a separate entry for a nested prompt. Page indices
-- start at zero and reach the page count while the final page is closing.
local shown = {}
reader.on_state_loaded(function() shown = {} end)
reader.on_frame(function()
    -- Window hide flag and the backlog task in the UI task list.
    local covered = mem.u8(0x53A516) ~= 0 or mem.u32(0x5E2B70) ~= 0
    for slot = 0, 7 do
        local w = mem.u32(FIRST_SLOT + slot * 32)
        local page, key
        if valid(w) and mem.u8(w) == 4 then
            page = mem.u16(w + 0x2c)
            if page < mem.u16(w + 0x2e) then key = mem.u32(w + 0x1c) end
        end

        local item = shown[slot]
        local window = "message" .. slot
        if item and (item.key ~= key or item.page ~= page) then
            if item.visible then reader.layout(window, nil) end
            shown[slot], item = nil, nil
        end
        if key and not item and not covered then
            local line, glyphs = read_rows(mem.u32(w + 0x20))
            if line then
                local speaker = read_rows(mem.u32(w + 0x14))
                reader.emit{window = window, text = line, speaker = speaker}
                item = {key = key, page = page, glyphs = glyphs, visible = false}
                shown[slot] = item
            end
        end
        if item and item.visible == covered then
            item.visible = not covered
            reader.layout(window, item.visible and {
                screen = "top", space = {400, 240}, glyphs = item.glyphs
            } or nil)
        end
    end
end)
