-- reader: title Fate/hollow ataraxia
-- reader: version Japanese Vita PCSG00386, build E3AE7001
-- reader: reads Full-page story narration and ruby
-- reader: no hooks
if reader.build_id ~= "E3AE7001" then error("Expected Japanese PCSG00386 E3AE7001") end

-- HuneX, as in PCSG01015, but with 40-byte tokens and <base,reading> ruby.
local STATE = reader.base + 0x59ab30
local TEXT = reader.base + 0x599e9a
-- The two page buffers alternate as the story advances.
local LAYERS = reader.base + 0x3d28d0

local function page(raw)
    -- The ends and middle of the game's long rule are private CP932 cells.
    local chars, pos = {}, 1
    while pos <= #raw do
        local lead = raw:byte(pos)
        local wide = (lead >= 0x81 and lead <= 0x9f) or lead >= 0xe0
        local bytes = raw:sub(pos, pos + (wide and 1 or 0))
        local c = text.sjis(bytes)
        if bytes == "\xec\x4a" or bytes == "\xec\x46" or bytes == "\xec\x48" then c = "―" end
        if not c or utf8.len(c) ~= 1 then return end
        chars[#chars + 1] = c
        pos = pos + #bytes
    end
    local s = table.concat(chars)
    local index = mem.u8(reader.base + 0x69d381)
    if index ~= 0 and index ~= 1 then return end
    local layer = LAYERS + 0x190 * index
    local n, rows = mem.u16(layer), mem.u16(layer + 12)
    local records = mem.u32(layer + 0x16c)
    if not s or utf8.len(s) ~= n or n > 500 or rows < 1 or rows > 32 then return end
    if not records or records < 0x80000000 or records > 0x90000000 then return end
    local heights, tops, y = {}, {}, 0
    for row = 0, rows - 1 do
        heights[row] = mem.f32(layer + 0xec + row * 4)
        tops[row] = y
        y = y + heights[row] + mem.u16(layer + 16)
    end
    local b, glyphs = reader.builder(), {}
    local parts = {}
    local function flush()
        if #glyphs > 0 then
            parts[#parts + 1] = {text = b:text(), ruby = b:ruby(), glyphs = glyphs}
            b, glyphs = reader.builder(), {}
        end
    end
    local base, reading, i = nil, nil, 0
    for _, code in utf8.codes(s) do
        local c = utf8.char(code)
        local token = records + i * 40
        i = i + 1
        local flag = mem.u16(token) & 3
        if c == "^" then
            flush()
        elseif c == "<" then
            base = ""
        elseif c == "," and base then
            reading = ""
        elseif c == ">" and base and reading then
            b:add_ruby(base, reading)
            base, reading = nil, nil
        elseif reading then
            reading = reading .. c
        elseif flag == 1 and c ~= "　" then
            if base then base = base .. c else b:add(c) end
            local row = mem.u16(token + 4)
            if row >= rows then return end
            local x = mem.f32(token + 24)
            local dy = mem.f32(token + 28)
            glyphs[#glyphs + 1] = {
                126 + 1.5 * x, 67 + 1.5 * (tops[row] + dy), 27.6, 1.5 * heights[row]
            }
        end
    end
    if base then return end
    flush()
    return parts
end

-- The engine appends paragraphs to the same buffer. Keep the older ones
-- clickable without sending them to the reader again as each new one arrives.
local last, previous, visible = nil, {}, false
reader.on_frame(function()
    if mem.u32(STATE) ~= 0x540 or mem.u32(reader.base + 0x4a6168) ~= 0
        or mem.u32(reader.base + 0x6988ac) ~= 0 then
        if visible then
            for i = 1, #previous do reader.layout("story" .. i, nil) end
        end
        visible = false
        return
    end
    local raw = mem.cstr(TEXT, 1000)
    if not raw or raw == "" or (visible and raw == last) then return end
    local parts = page(raw)
    if not parts then return end
    for i, part in ipairs(parts) do
        local window = "story" .. i
        if not previous[i] or previous[i].text ~= part.text then
            reader.emit{window = window, text = part.text, ruby = part.ruby}
        end
        reader.layout(window, {space = {960, 544}, glyphs = part.glyphs})
    end
    for i = #parts + 1, #previous do reader.layout("story" .. i, nil) end
    visible, last, previous = true, raw, parts
end)
