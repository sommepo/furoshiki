-- reader: no hooks
-- reader: title Secret of Evangelion
-- reader: reads Completed dialogue in the portrait window. The opening movie, portraits and map are not read.
-- reader: version SLPM-66569 C4249976
-- Message address from LunaHook PCSX2_1.cpp (SLPM-66569). The writer appends
-- CP932 bytes and hard line feeds while drawing. Wait for the end flag.
if reader.build_id ~= "C4249976" then error("Expected SLPM-66569 C4249976") end

local message = 0x842e48
local shown, last
local function clear()
    if shown then reader.layout("message", nil) end
    shown = nil
end
reader.on_state_loaded(function() shown, last = nil, nil end)
reader.on_frame(function()
    if mem.u32(message-20) ~= 1 or mem.u32(message-12) ~= 2 then last = nil return clear() end
    if mem.u32(0x845144) ~= 1 then return clear() end -- Square hides the portrait panel
    local len = (mem.u32(message-4) or 0) - message
    if len < 2 or len > 160 then return clear() end
    local raw = mem.read(message,len)
    if not raw or raw == shown then return end
    local s = text.sjis(raw)
    if not s or s == "" then return clear() end
    local cells, x, y = {}, 395, 548
    for _, code in utf8.codes(s) do
        if code == 10 then
            x, y = 395, y + 41
        else
            local width = code < 128 and 15 or 29
            cells[#cells+1] = {x,y,width,37}
            x = x + width
        end
    end
    if last ~= raw then
        reader.emit{window="message", text=(s:gsub("\n",""))}
        last = raw
    end
    reader.layout("message", {glyphs=cells})
    shown = raw
end)
