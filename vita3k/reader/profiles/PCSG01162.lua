-- reader: title Collar×Malice -Unlimited-
-- reader: version Japanese Vita PCSG01162, build 822DA043
-- reader: reads Story captions
-- reader: no hooks
if reader.build_id ~= "822DA043" then error("Expected Japanese PCSG01162 822DA043") end

local POOL = reader.base + 0x356a7c
local PAGE = reader.base + 0x210e9
local MESSAGE = reader.base + 0x38f71
local function valid(p)
    return p and p >= 0x81000000 and p < 0x90000000 and p % 4 == 0
end

local function controller()
    local pool = mem.u32(POOL)
    if not valid(pool) then return end
    local first, limit = mem.u32(pool + 8), mem.u32(pool + 12)
    if not valid(first) or not valid(limit) or limit - first > 512 * 44 then return end
    for t = first, limit - 44, 44 do
        if mem.u32(t + 32) == PAGE and mem.u32(t) == pool then return t end
    end
end

local function render(font, x, y)
    if not valid(font) then return end
    local cells, n = mem.u32(font), mem.u32(font + 8)
    if not valid(cells) or not n or n < 1 or n > 512 then return end
    if not x or not y or x < 0 or y < 0 or x >= 960 or y >= 544 then return end
    local chars, glyphs = {}, {}
    for i = 0, n - 1 do
        -- Each 64-byte cell holds the UTF-8 bytes as a big-endian number.
        local c = cells + 64 * i
        local len = mem.u32(c + 60)
        if not len or len < 1 or len > 4 then return end
        local ch = mem.read(c + 56, len):reverse()
        if utf8.len(ch) ~= 1 then return end
        local dx, dy = mem.f32(c + 36), mem.f32(c + 40)
        local w = mem.f32(c + 20) * mem.f32(c + 28)
        local h = mem.f32(c + 24) * mem.f32(c + 32)
        chars[#chars + 1] = ch
        glyphs[#glyphs + 1] = {x + dx - w, y + dy - h, 2 * w, 2 * h}
    end
    return table.concat(chars), glyphs
end


-- The message controller owns the active text tasks. Read their positioned
-- glyph runs after substitutions, with its on-screen position.
local function message(t)
    local p = mem.u32(t + 36)
    if not valid(p) then return end
    local obj = mem.u32(p)
    if not valid(obj) or mem.cstr(obj + 112, 16) ~= "advTalkMsg" then return end
    if mem.f32(obj + 0x44) ~= 1 then return end
    local data = mem.u32(obj + 108)
    if not valid(data) then return end
    return render(mem.u32(data + 4), mem.f32(obj + 24), mem.f32(obj + 28))
end

local root, last, visible
local function covered()
    local parent = root and mem.u32(root + 12)
    if not valid(parent) or mem.u32(parent + 32) ~= reader.base + 0xebd then return true end
    local state = mem.u32(parent + 36)
    return not valid(state) or mem.u32(state + 4) ~= 0
end

reader.on_frame(function()
    if not root or mem.u32(root + 32) ~= PAGE then root = controller() end
    local t = root and mem.u32(root + 16)
    for i = 1, 16 do
        if not valid(t) or mem.u32(t + 12) ~= root then break end
        if mem.u32(t + 32) == MESSAGE then
            local line, glyphs = message(t)
            if line then
                if covered() then
                    if visible then reader.layout("caption", nil) end
                    visible = false
                    return
                end
                if line ~= last then reader.emit{window = "caption", text = line} end
                if line ~= last or not visible then
                    reader.layout("caption", {space = {960, 544}, glyphs = glyphs})
                    last, visible = line, true
                end
                return
            end
        end
        t = mem.u32(t + 8)
    end
    if visible then reader.layout("caption", nil) end
    last, visible = nil, false
end)
