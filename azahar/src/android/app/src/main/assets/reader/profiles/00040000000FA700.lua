-- reader: no hooks
-- reader: title Fate/kaleid liner プリズマ☆イリヤ (Prisma Illya)
-- reader: version 00040000000FA700 Japanese 3DS cartridge
-- reader: reads Upper screen story conversation and speaker. No map or battles.
-- Identify the Japanese executable by its startup calls.
if mem.u32(0x100004)~=0xeb0034f2 or mem.u32(0x100008)~=0xeb05be5a or
   mem.u32(0x100010)~=0xfa000a83 or mem.u32(0x10001c)~=0xeb05be84 then
    error("Expected Japanese 00040000000FA700")
end
local last,pending,ticks,visible
local function hide()
    if visible then reader.layout("talk",nil) end
    visible=false
end
reader.on_state_loaded(function() last,pending,visible=nil,nil,nil end)
-- The three UTF-8 fields are inline in the pane objects. Check the
-- self-links and field capacities in case the scene has been unloaded.
local function field(p,size)
    if mem.u32(p)~=p or mem.u32(p+4)~=p or mem.u16(p+16)~=size then return end
    local s=mem.cstr(p+18,size)
    if s and utf8.len(s) then return s end
end
reader.on_frame(function()
    -- The parent keeps the old rows when it hides during scene changes.
    if mem.u8(0x0800bbb4)~=15 then
        pending=nil
        return hide()
    end
    local name=field(0x08009d8c,24)
    local a,b=field(0x0800b080,66),field(0x0800b490,66)
    if not name or not a or not b or a:match("^ *$") then
        -- The rows are blank before each message, which can repeat the last one.
        pending,last=nil,nil
        return hide()
    end
    -- The pane may be updated one character at a time.
    local key=name.."\0"..a.."\0"..b
    if pending~=key then
        pending,ticks=key,0
        return hide()
    end
    if visible then return end
    ticks=ticks+1
    if ticks<12 then return end
    local cells,line={},""
    for i,row in ipairs({a,b}) do
        local x=25
        row=row:gsub(" +$","")
        for _,c in utf8.codes(row) do
            local w=c<128 and 8 or 16
            cells[#cells+1]={x,169+(i-1)*25,w,18}
            x=x+w
        end
        line=line..row
    end
    if key~=last then
        reader.emit{window="talk",speaker=name,text=line}
        last=key
    end
    reader.layout("talk",{screen="top",space={400,240},glyphs=cells})
    visible=true
end)
