-- reader: no hooks
-- reader: title Koutetsu no Girlfriend 2nd
-- reader: version SLPM-65867 C06A0DE3
-- reader: reads Dialogue and speaker in the 4:3 text panel. Other aspect ratios and choices untested.
-- LunaHook's SLPM65867 filter identifies the print commands. The PS2
-- interpreter stops at text.wait. Work back from that instruction to the
-- most recent clear, joining print commands separated by timed pauses.
if reader.build_id ~= "C06A0DE3" then error("Expected SLPM-65867 C06A0DE3") end
local current, last
local function hide()
    if current then reader.layout("dialogue",nil) end
    current = nil
end
reader.on_state_loaded(function() current,last = nil,nil end)
reader.on_frame(function()
    local pc = mem.u32(0x1b12bc)
    if not pc or pc < 0x500000 or pc >= 0x600000 or mem.u32(0x1b0ee4) ~= 1 or
        mem.u32(0x1b0ee8) == 0 or mem.cstr(pc,12) ~= "text.wait" then return hide() end
    if pc == current then return end
    local data = mem.read(pc-1024,1024)
    if not data then return hide() end
    local parts = {}
    for cmd in data:gmatch('print"([^%z]-)"%z') do
        if cmd:sub(1,2) == "@c" then parts = {} end
        parts[#parts+1] = cmd
    end
    if #parts == 0 then return hide() end
    local full = text.sjis(table.concat(parts))
    local name,s = full:match("^@c@%[(.-)@%]@n(.*)$")
    s = s or full:gsub("^@c","")
    if s == "" then return hide() end
    local cells, y = {}, 248
    for row in (s.."@n"):gmatch("(.-)@n") do
        local x = 81
        for _, c in utf8.codes(row) do
            local w = c < 128 and 6 or 12
            if x+w > 395 then x,y = 81,y+14 end
            cells[#cells+1] = {x,y,w,13}
            x = x+w
        end
        y = y+14
    end
    local line = s:gsub("@n","")
    if last ~= pc..full then
        reader.emit{window="dialogue",speaker=name,text=line}
        last = pc..full
    end
    reader.layout("dialogue",{space={480,272},glyphs=cells})
    current = pc
end)
