-- reader: no hooks
-- reader: title Fate/EXTRA
-- reader: version NPJH50247 590929EE
-- reader: reads Completed story paragraphs and portrait dialogue with names. Excludes choices and combat.
-- LunaHook's NPJH50247 entry in ppsspp_1.cpp identified the formatter.
-- The display list preserves multiple paragraphs. Each carries its origin,
-- row pitch, buffer and number of characters already drawn.
if reader.build_id ~= "590929EE" then error("Expected NPJH50247 590929EE") end
-- A second text command draws the portrait label in a fixed-width field. The
-- label's position can also stand in data left over from an earlier list, so
-- take the first match that is a text command.
local function label(a)
    local commands=mem.read(a,2048)
    if not commands then return "" end
    local sig=string.pack("<ff",56,253)
    local i=commands:find(sig,9,true)
    while i do
        local at=i-8
        if at+151<=#commands and string.unpack("<I4",commands,at)==4
            and string.unpack("<I4",commands,at+72)==a+at-1+88 then
            return text.sjis(commands:sub(at+88,at+151):match("^[^%z]*"))
        end
        i=commands:find(sig,i+1,true)
    end
    return ""
end
local pages={}
local function hide(p)
    if p.visible then reader.layout(p.id,nil) end
    p.visible=false
end
reader.on_state_loaded(function() pages={} end)
reader.on_frame(function()
    if mem.u32(0x08a5e44c)~=0 then
        for _,p in pairs(pages) do hide(p) end
        return
    end
    local a=mem.u32(0x08977930)
    local seen={}
    for i=1,12 do
        if not a or a<0x08800000 or a>=0x09fff000 or mem.u32(a)~=4 then break end
        local x,y=mem.f32(a+8),mem.f32(a+12)
        local w,h=mem.u32(a+60),mem.u32(a+64)
        if w~=15 or h~=24 or (x~=15 and x~=140) or y<20 or y>265 or mem.u32(a+72)~=a+88 then break end
        local raw=mem.cstr(a+88,1024)
        if not raw or raw=="" then break end
        local s=text.sjis(raw):gsub("#RUBS.-#RUBE(.-)#REND","%1"):gsub("#C%d%d%d%d%d%d%d%d%d",""):gsub("#CDEF","")
        local line=s:gsub("\n","")
        if #line>0 and mem.u32(a+32)>=utf8.len(line) then
            local p=pages[i]
            local id="story"..i
            if not p or p.line~=line or p.y~=y then
                local cells,cy,start={},y-8,x
                for _,c in utf8.codes(s) do
                    if c==10 then x,cy=start,cy+h
                    else
                        local dx=c<128 and w/2 or w
                        cells[#cells+1]={x,cy,dx,16}
                        x=x+dx
                    end
                end
                reader.emit{window=id,text=line,speaker=start==140 and label(a) or ""}
                p={id=id,line=line,y=y,layout={space={480,272},glyphs=cells}}
                pages[i]=p
            end
            if not p.visible then reader.layout(id,p.layout) end
            p.visible,seen[i],p.missing=true,true,0
        end
        a=mem.u32(a+4)
    end
    for i,p in pairs(pages) do
        if not seen[i] then
            p.missing=p.missing+1
            if p.missing>2 then hide(p) pages[i]=nil end
        end
    end
end)
