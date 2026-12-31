-- reader: no hooks
-- reader: title Zero Escape: Virtue's Last Reward
-- reader: version 000400000005DE00 Japanese 3DS cartridge
-- reader: reads Dialogue and speaker labels on the upper screen. Excludes cutscenes, puzzles and choices.
-- This build has two HUD text objects with UTF-8 strings. The message
-- accumulates <K> segments, and <P> closes the page. Only emit new segments.
-- Check the panel's vtable and the code of its update routine.
if mem.u32(0x3cd748)~=0x174748 or mem.u32(0x174748)~=0xe92d4ff0 or
   mem.u32(0x17474c)~=0xe24dd044 or mem.u32(0x17475c)~=0xe59fa2a8 then
    error("Expected the Japanese 000400000005DE00 HUD")
end

local last, parts = "",{}
local function hide(reset)
    for _,part in ipairs(parts) do
        if part.visible then reader.layout(part.id,nil) end
        part.visible=false
    end
    if reset then last,parts="",{} end
end
local function string_at(field,max)
    local p=mem.u32(field)
    if p and p>=0x8000000 and p<0xa000000 then
        local s=mem.cstr(p,max)
        if s and utf8.len(s) then return s end
    end
    return ""
end
reader.on_state_loaded(function() last,parts="",{} end)
reader.on_frame(function()
    local w=mem.u32(0x84a8f54)
    if not w or w<0x8000000 or w>0x9ff0000 or mem.u32(w)~=0x3cd714 then return hide(true) end
    if mem.u32(w+0x458)~=2 then return hide(false) end -- log
    if mem.u32(w+0x7e4)~=1 or mem.u32(w+0x7e0)==0 then return hide(true) end
    local raw=string_at(w+0x8e8,2048)
    if raw=="" then return hide(true) end
    local s=raw:gsub("<[Nn]>","\n"):gsub("<[^>]*>","")
    if s:sub(1,#last)~=last then hide(true) end
    if s~=last and #s>0 then
        local x,y=10,194
        local cells={}
        for i,c in utf8.codes(s) do
            if c==10 then
                x,y=10,y+17
            else
                if x>=388 then x,y=10,y+17 end
                if i>#last then cells[#cells+1]={x,y,14,15} end
                x=x+14
            end
        end
        local part=s:sub(#last+1):gsub("\n","")
        local speaker=""
        if mem.u32(0x84a9274)==1 then speaker=string_at(0x84a92f4,96) end
        if #part>0 then
            local id="text"..(#parts+1)
            reader.emit{window=id,text=part,speaker=speaker}
            parts[#parts+1]={id=id,layout={screen="top",space={400,240},glyphs=cells}}
        end
        last=s
    end
    for _,part in ipairs(parts) do
        if not part.visible then reader.layout(part.id,part.layout) end
        part.visible=true
    end
end)
