-- reader: title Fate/EXTELLA
-- reader: version Japanese Vita PCSG00600, build 203C1326
-- reader: reads Opening story narration with ruby
-- reader: no hooks
if reader.build_id ~= "203C1326" then error("Expected Japanese PCSG00600 203C1326") end

local function message()
    local o = mem.u32(reader.base + 0x7ab3cc)
    if not o or o == 0 or mem.u32(o) ~= reader.base + 0x79396c then return end
    -- The story scene changes from 0x02 to 0x82 while the backlog is open.
    local scene = mem.u32(o + 0x20)
    if not scene or scene == 0 or mem.u32(scene + 0x10) ~= 2 then return end
    local ptr = mem.u32(o + 0x48)
    if not ptr or ptr == 0 then return end
    local n = mem.u32(o + 0xd8)
    if not n or n == 0 or n ~= mem.u32(o + 0xdc) then return end
    local raw = mem.wstr(ptr, 2048)
    if raw then return text.utf16le(raw), n end
end

local function add_row(b, row)
    local pos = 1
    while true do
        local a, z, reading, base = row:find("<ruby/([^>]+)>(.-)</ruby>", pos)
        if not a then
            b:add(row:sub(pos))
            return
        end
        b:add(row:sub(pos, a - 1))
        b:add_ruby(base, reading)
        pos = z + 1
    end
end

-- A page can already contain the text after the next button prompt.
-- Count base characters, including the indentation but excluding line breaks.
local function parse(s, n)
    local center = s:find("^<v_center>")
    s = s:gsub("^<v_center>", ""):gsub("</h_center><h_center>", "<br><h_center>")
    local _, breaks = s:gsub("<br>", "")
    local y = center and 261 - 20 * breaks or 80
    local parts, total = {}, 0
    for part in (s .. "<wait_return>"):gmatch("(.-)<wait_return>") do
        local b, glyphs = reader.builder(), {}
        for row in (part .. "<br>"):gmatch("(.-)<br>") do
            local centered = row:find("^<h_center>")
            row = row:gsub("^<h_center>", ""):gsub("</h_center>$", "")
            local plain = row:gsub("<ruby/[^>]+>(.-)</ruby>", "%1")
            if plain:find("[<>]") then return end
            local count = utf8.len(plain)
            if not count or count > 33 then return end
            local x = centered and 480 - count * 11 or 118
            if count > 0 then
                if #glyphs > 0 then
                    b:add("\n")
                    glyphs[#glyphs + 1] = false
                end
                add_row(b, row)
                for j = 1, count do
                    glyphs[#glyphs + 1] = {x, y, 22, 22}
                    x = x + 22
                end
                total = total + count
            end
            y = y + 40
        end
        -- The wait tag itself does not move the pen.
        y = y - 40
        if total > n then break end
        if #glyphs > 0 then
            parts[#parts + 1] = {text = b:text(), ruby = b:ruby(), glyphs = glyphs}
        end
    end
    return parts
end

local last, count, previous = nil, nil, {}
reader.on_frame(function()
    local s, n = message()
    if s == last and n == count then return end
    local parts = s and parse(s, n) or {}
    for i, part in ipairs(parts) do
        local window = "story" .. i
        if not previous[i] or previous[i].text ~= part.text then
            reader.emit{window = window, text = part.text, ruby = part.ruby}
        end
        reader.layout(window, {space = {960, 544}, glyphs = part.glyphs})
    end
    for i = #parts + 1, #previous do reader.layout("story" .. i, nil) end
    last, count = s, n
    if s then previous = parts end
end)
