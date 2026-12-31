-- reader: no hooks
-- reader: title Dies irae ~Amantes amentes~
-- reader: version Disc 1 ULJM06107 1.02 BFD27510
-- reader: reads Prologue narration and furigana. Speaker plates and choices untested.
-- LunaHook ppsspp_1.cpp identifies the script parser, but it gets the entire
-- page in advance. Follow the rendered text object's array instead. Each
-- entry holds a big-endian SJIS code as an integer, bounds and a ruby flag.
if reader.build_id ~= "BFD27510" then error("Expected ULJM06107 BFD27510") end
local function address(a) return a and a>=0x08800000 and a<0x09ff0000 end
local page, upto, length
local windows = {}
local function clear(reset)
    for _,v in ipairs(windows) do
        if v.visible then reader.layout(v.id,nil) end
        v.visible = false
    end
    if reset then page,upto,windows = nil,nil,{} end
end
reader.on_state_loaded(function() page,upto,windows = nil,nil,{} end)

reader.on_frame(function()
    local w=mem.u32(0x089b73d0)
    if not address(w) or mem.u32(0x08d6c460)~=0 or mem.u32(0x08d6c640)~=0 then return clear() end
    local p=mem.u32(w+0x20)
    if not address(p) then return clear() end
    local base,n,total=mem.u32(p+0x54),mem.u32(p+0x78),mem.u32(p+0x58)
    if not address(base) or not n or n==0 or n>total or total>512 then return clear() end
    -- A new page can be given the memory of the last one, so compare the length too.
    if page ~= base or length ~= total or n < upto then
        clear(true)
        page,upto,length = base,0,total
    end
    for _,v in ipairs(windows) do
        if not v.visible then reader.layout(v.id,v.layout) end
        v.visible=true
    end
    -- The end index jumps to the next wait when the fade starts. Do not
    -- re-emit prior sentences on a growing page.
    if n == upto or mem.f32(p+0x70)<0.45 then return end
    local raw=mem.read(base+36*upto,36*(n-upto))
    if not raw or #raw~=36*(n-upto) then return clear() end
    local cells,letters,ruby={},{},{}
    local rt
    for j=1,#raw,36 do
        local c,x,y,right,bottom,_,size=string.unpack("<I4i4i4i4i4I4I4",raw,j)
        if c==0 or c>65535 then return clear() end
        local s=text.sjis(c>255 and string.char(c>>8,c&255) or string.char(c))
        if size>>16==1 then
            if not rt then
                rt={x=x,y=y,reading=""}
                ruby[#ruby+1]=rt
            end
            rt.right,rt.reading=right,rt.reading..s
        else
            rt=nil
            if s~="　" or x>20 then
                cells[#cells+1]={x,y,right-x,bottom-y}
                letters[#letters+1]=s
            end
        end
    end
    for _,r in ipairs(ruby) do
        for i,cell in ipairs(cells) do
            local mid=cell[1]+cell[3]/2
            if cell[2]==r.y+8 and mid>=r.x and mid<r.right then
                r.start=r.start or i-1
                r.length=i-r.start
            end
        end
    end
    local annotations={}
    for _,r in ipairs(ruby) do
        if r.start then annotations[#annotations+1]={start=r.start,length=r.length,reading=r.reading} end
    end
    local s=table.concat(letters)
    if s=="" then return clear() end
    local id="page"..upto
    local layout={space={480,272},glyphs=cells}
    reader.emit{window=id,text=s,ruby=annotations}
    reader.layout(id,layout)
    windows[#windows+1]={id=id,layout=layout,visible=true}
    upto=n
end)
