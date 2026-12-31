-- reader: title Collar×Malice
-- reader: version Japanese Vita PCSG00866, build A1D383EB
-- reader: reads Full-page story narration
-- reader: no hooks
if reader.build_id ~= "A1D383EB" then error("Expected Japanese PCSG00866 A1D383EB") end

-- The task pool contains a page controller. Its children are the paragraphs
-- in reading order. Text already resolved by the renderer includes line wraps.
local POOL = reader.base + 0x3545ec
local PAGE = reader.base + 0x1f247
local PARAGRAPH = reader.base + 0x1e721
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

local function render(p)
    local font = mem.u32(p + 0x38)
    if not valid(font) then return end
    local cells, n = mem.u32(font), mem.u32(font + 8)
    if not valid(cells) or not n or n < 1 or n > 512 then return end
    local x, y = mem.f32(p + 0x150), mem.f32(p + 0x154)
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

local root, previous = nil, {}
reader.on_frame(function()
    if not root or mem.u32(root + 32) ~= PAGE then root = controller() end
    local task = root and mem.u32(root + 16)
    local seen = {}
    for i = 1, 24 do
        if not valid(task) or mem.u32(task + 12) ~= root then break end
        local p = mem.u32(task + 36)
        if mem.u32(task + 32) == PARAGRAPH and valid(p) then
            local window = "paragraph" .. i
            local item = previous[window]
            local visible = mem.f32(p + 0x160) == 1
            local source = visible and mem.cstr(p + 60, 256)
            if visible and (not item or item.p ~= p or item.source ~= source) then
                local line, glyphs = render(p)
                if line then
                    reader.emit{window = window, text = line}
                    item = {p = p, glyphs = glyphs, source = source}
                end
            end
            if item then
                if item.visible ~= visible then
                    reader.layout(window, visible and {
                        space = {960, 544}, glyphs = item.glyphs
                    } or nil)
                    item.visible = visible
                end
                seen[window] = item
            end
        end
        task = mem.u32(task + 8)
    end
    for i = 1, 24 do
        local window = "paragraph" .. i
        local item = previous[window]
        if item and not seen[window] and item.visible then reader.layout(window, nil) end
    end
    previous = seen
end)
