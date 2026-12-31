-- reader: title Koutetsu no Girlfriend Tokubetsu-hen Portable
-- reader: reads Voiced subtitles and their speakers. Excludes movies, choices and unscripted speech.
-- reader: version ULJM05456 1.01, 95868132
-- Hook from LunaHook ppsspp_1.cpp (ULJM05456). The parser visits every
-- suffix of the stack string. Only the start contains the full speaker.
-- The centered cell positions approximate the game's proportional type.
if reader.build_id ~= "95868132" then error("Expected ULJM05456 95868132") end

local pending, active
reader.hook(0x0882aaa4, function(cpu)
    if cpu.a1 ~= 0x09fff515 then return end
    local raw = mem.cstr(cpu.a1, 512)
    if not raw then return end
    local who, line = text.sjis(raw):match("^(.-)「%$%a%d%d%d%d%d *(.-)」%d*$")
    if line and line ~= "" then
        pending = {speaker=who, text=line, window="sub"}
    end
end)

reader.on_state_loaded(function() pending, active = nil, nil end)
reader.on_frame(function(frame)
    if pending then
        local cells, x = {}, 0
        for _, c in utf8.codes(pending.text) do
            local width = c < 128 and 7 or 14
            cells[#cells+1] = {x,219,width,17}
            x = x + width
        end
        for _, cell in ipairs(cells) do cell[1] = cell[1] + (480-x)/2 end
        reader.emit(pending)
        reader.layout("sub", {space={480,272}, glyphs=cells})
        pending, active = nil, frame
    elseif active and (frame-active > 480 or
            (frame-active > 12 and mem.u32(0x08a092b0) == 0)) then
        reader.layout("sub", nil)
        active = nil
    end
end)
