-- reader: no hooks
-- reader: title 戦極姫 ～戦乱に舞う乙女達～ (Sengoku Hime)
-- reader: version SLPM-55225 5F8A471D
-- reader: reads Event dialogue and narration, including speaker. No strategy UI.
if reader.build_id~="5F8A471D" then error("Expected SLPM-55225 5F8A471D") end

-- History uses separate arrays for names and pages. A page can be populated
-- before the typewriter finishes. The draw loop advances 24 units per row.
local last,shown
local function hide()
    if shown then reader.layout("event",nil) end
    shown=false
end
reader.on_state_loaded(function() last,shown=nil,nil end)
reader.on_frame(function()
    local i=mem.u32(0x30b9dc)
    if not i or i>=256 or mem.u32(0x1060220)~=0 or mem.u32(0x1ffe320)~=i
        or mem.u32(0x1ffe328)~=4 then return hide() end
    local height=mem.u32(0x1ffe3c0)
    if not height or height<24 or height>96 or height%24~=0 then return hide() end
    local raw=mem.read(0xc290e0+512*i,256)
    local name=mem.read(0xc490e0+16*i,16)
    if not raw or not name then return hide() end
    -- A message can repeat the words of the one before it.
    local key=i..name..raw
    if shown and key==last then return end
    local line,cells="",{}
    for row=0,3 do
        local s=raw:sub(1+64*row,64+64*row):match("^[^%z]*")
        if row*24>=height and s~="" then return hide() end
        local x=22.5
        s=text.sjis(s)
        for _,c in utf8.codes(s) do
            local w=c<128 and 6.22 or 12.44
            cells[#cells+1]={x,199+18.15*row,w,14}
            x=x+w
        end
        line=line..s
    end
    if line=="" then return hide() end
    if key~=last then
        reader.emit{window="event",text=line,speaker=text.sjis(name:match("^[^%z]*"))}
        last=key
    end
    reader.layout("event",{space={363,272},glyphs=cells})
    shown=true
end)
