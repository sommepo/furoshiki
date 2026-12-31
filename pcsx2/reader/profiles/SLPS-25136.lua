-- reader: no hooks
-- reader: title Kuon no Kizuna Sairinshou
-- reader: reads Story pages at the two button waits. Choices and other windows not covered.
-- reader: version SLPS-25136 001CCFA1
-- The interpreter stops just past <B1> (more) or <B2> (page).
-- Its 48-byte rows already have commands removed and player names expanded.
if reader.build_id ~= "001CCFA1" then error("Expected SLPS-25136 001CCFA1") end
local parts, previous, seen = {}, "", nil
local function hide(reset)
    for _,v in ipairs(parts) do
        if v.open then reader.layout(v.id,nil) end
        v.open=false
    end
    if reset then parts, previous, seen = {}, "", nil end
end
reader.on_state_loaded(function() parts,previous,seen = {}, "", nil end)
reader.on_frame(function()
    if mem.u32(0x2ff884) ~= 0 then return hide(false) end -- Start menu / Triangle log
    local row,col = mem.u32(0x2e39e0),mem.u32(0x2e39dc)
    if row>10 or col>24 or (row==0 and col==0) then return hide(true) end
    local pc=mem.u32(0x2e39f0)+mem.u32(0x2e39f4)
    if pc<0x800004 or pc>=0xc00000 then return hide(true) end
    if pc~=seen then
        local op=mem.read(pc-4,4)
        if op~="<B1>" and op~="<B2>" then return end
        local cells,chars={},{}
        for y=0,row do
            local s=text.sjis(mem.cstr(0x2ffb88+48*y,48))
            local x=77
            for _,c in utf8.codes(s) do
                local width=c<128 and 7.1 or 14.2
                if c~=0x3000 or x>77 then
                    chars[#chars+1]=utf8.char(c)
                    cells[#cells+1]={x,27+y*22,width,17}
                end
                x=x+width
            end
        end
        local full=table.concat(chars)
        if full:sub(1,#previous)~=previous then hide(true) end
        if #full>#previous then
            local id="part"..(#parts+1)
            local glyphs={}
            for i=utf8.len(previous)+1,#cells do glyphs[#glyphs+1]=cells[i] end
            reader.emit{window=id,text=full:sub(#previous+1)}
            parts[#parts+1]={id=id,layout={space={480,272},glyphs=glyphs}}
        end
        previous,seen=full,pc
    end
    for _,v in ipairs(parts) do
        if not v.open then reader.layout(v.id,v.layout) end
        v.open=true
    end
end)
