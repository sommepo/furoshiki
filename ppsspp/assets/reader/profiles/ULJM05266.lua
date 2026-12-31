-- reader: no hooks
-- reader: title フェイト/タイガーころしあむ (Fate/Tiger Colosseum)
-- reader: version ULJM05266 1.01 F0E70D3D
-- reader: reads Story mode speech balloons. No scrolling introduction or battle UI.
if reader.build_id~="F0E70D3D" then error("Expected ULJM05266 F0E70D3D") end

-- Each balloon has its own origin, a centered 16-byte name and a buffer
-- of NUL-terminated rows. The other balloon can stay up across several turns.
local last,visible={},{}
local function hide(id)
    if visible[id] then reader.layout(id,nil) end
    visible[id]=nil
end
local function balloon(id,p)
    if not p or p<0x08800000 or p>0x09fff000 or mem.u32(p)~=0x0892447c
        or mem.u8(p+0x8c)~=1 or mem.u8(p+0x8d)~=1 or mem.u32(0x08c12e08)~=0 then
        return hide(id)
    end
    local size,rows=mem.u32(p+24),mem.u32(p+28)
    if not size or size<2 or size>512 or not rows or rows<1 or rows>5 then return hide(id) end
    local x,y=mem.f32(p+32),mem.f32(p+36)
    if not x or not y or x<0 or y<0 or x>180 or y>168 then return hide(id) end
    local data=mem.read(mem.u32(p+64),size)
    local name=mem.read(p+92,16)
    if not data or not name then return hide(id) end
    local key=name..data
    if visible[id] and last[id]==key then return end
    local line,cells,n="",{},0
    for raw in data:gmatch("([^%z]*)%z") do
        local s=text.sjis(raw)
        local left=x+20
        for _,c in utf8.codes(s) do
            local width=c<128 and 7.5 or 15
            cells[#cells+1]={left,y+38+14*n,width,14}
            left=left+width
        end
        n=n+1
        line=line..s
    end
    if n~=rows or line=="" then return hide(id) end
    if key~=last[id] then
        local speaker=text.sjis(name:match("^[^%z]*")):gsub("　","")
        reader.emit{window=id,speaker=speaker,text=line}
        last[id]=key
    end
    reader.layout(id,{space={480,272},glyphs=cells})
    visible[id]=true
end
reader.on_state_loaded(function() last,visible={},{} end)
reader.on_frame(function()
    balloon("upper",mem.u32(0x08c0e784))
    balloon("lower",mem.u32(0x08c0e788))
end)
