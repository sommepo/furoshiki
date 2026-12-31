-- reader: title To LOVEる ダークネス トゥループリンセス (To LOVE-Ru Darkness True Princess)
-- reader: version Japanese Vita PCSG00689, build 145287E1
-- reader: reads Dialogue and speaker names
-- reader: no hooks
if reader.build_id ~= "145287E1" then error("Expected Japanese PCSG00689 145287E1") end

local function ptr(a)
    local p = mem.u32(a)
    if p and p >= 0x80000000 and p < 0x90000000 and p % 4 == 0 then return p end
end

-- Identify the Mono script by name and check the native/managed association.
local function manager(p)
    local v = p and ptr(p)
    local class = v and ptr(v)
    local name = class and mem.u32(class + 36)
    if not name or mem.cstr(name, 32) ~= "ConversationManager" then return end
    local native = ptr(p + 12)
    if native and ptr(native + 20) == p then return p end
end

-- Try the observed allocation first. If Unity moved it, search a small part
-- of the scene heap each frame for native components with this vtable.
local cursor, root = 0x8a000000, nil
local signature = string.pack("<I4", reader.base + 0x1946a3c)
local function locate()
    local known = manager(0x8549fa54)
    if known then return known end
    local start = cursor
    cursor = cursor + 16384
    if cursor >= 0x8b000000 then cursor = 0x89000000 end
    local block = mem.read(start, 16384)
    if not block then return end
    local i = 1
    while i <= #block do
        i = block:find(signature, i, true)
        if not i then return end
        local p = manager(ptr(start + i - 1 + 20))
        if p then return p end
        i = i + 4
    end
end

local function value(label)
    local s = label and ptr(label + 88)
    local n = s and mem.u32(s + 8)
    if not n or n < 1 or n > 256 then return end
    local bytes = mem.read(s + 12, n * 2)
    if bytes and #bytes == 2 * n then return text.utf16le(bytes) end
end

local function cells(label, line)
    local generator = ptr(label + 92)
    local native = generator and ptr(generator + 8)
    local data = native and ptr(native + 16)
    if not data or mem.u32(native + 24) ~= utf8.len(line) + 1 then return end
    local chars, glyphs, i = {}, {}, 0
    for _, code in utf8.codes(line) do
        local cell = data + 12 * i
        local x, y, w = mem.f32(cell), mem.f32(cell + 4), mem.f32(cell + 8)
        if not w or w < 0 or w > 96 then return end
        if w > 0 and code ~= 10 and code ~= 13 then
            chars[#chars + 1] = utf8.char(code)
            glyphs[#glyphs + 1] = {132 + x * 5/6, 410 - y * 5/6, w * 5/6, 27}
        end
        i = i + 1
    end
    if #chars > 0 then return table.concat(chars), glyphs end
end

local last, who, visible
local function clear()
    if visible then reader.layout("message", nil) end
    visible = false
end

reader.on_frame(function()
    root = manager(root) or locate()
    if not root or mem.u8(root + 128) ~= 0 then return clear() end
    local label = ptr(root + 32)
    local native = label and ptr(label + 12)
    if not native or mem.u8(native + 29) ~= 1 then return clear() end
    local line, speaker = value(label), value(ptr(root + 28))
    local full = ptr(root + 60)
    if not line or not full or mem.u32(full + 8) ~= utf8.len(line) then return clear() end
    if visible and line == last and speaker == who then return end
    local body, glyphs = cells(label, line)
    if not body then return clear() end
    if last ~= line or who ~= speaker then
        reader.emit{window = "message", speaker = speaker, text = body}
    end
    reader.layout("message", {space = {960, 544}, glyphs = glyphs})
    last, who, visible = line, speaker, true
end)
