-- reader: no hooks
-- reader: title 戦極姫２・嵐 ～百華、戦乱辰風の如く～ (Sengoku Hime 2)
-- reader: version ULJM05774 1.03 121004D3
-- reader: reads Event dialogue, speaker and narration. No strategy interface or choices.
-- The live history entry has a name and three 64-byte CP932 rows.
-- Wait for the text task to reach its button wait before reading them.
if reader.build_id~="121004D3" then error("Expected ULJM05774 121004D3") end
local last,visible
local function hide()
    if visible then reader.layout("event",nil) end
    visible=false
end
reader.on_state_loaded(function() last,visible=nil,nil end)
reader.on_frame(function()
    if mem.u32(0x0896ad38)~=60 or mem.u32(0x08d2c290)~=2 then return hide() end
    local i=mem.u32(0x08d08730)
    if not i or i>=256 then return hide() end
    local entry=0x08d0873c+224*i
    local raw=mem.read(entry,224)
    if not raw then return hide() end
    -- A message can repeat the words of the one before it.
    local key=i..raw
    if visible and last==key then return end
    local function field(p,size)
        return text.sjis(raw:sub(p,p+size-1):match("^[^%z]*"))
    end
    local name=field(1,32):gsub("^ +",""):gsub(" +$","")
    local line,cells="",{}
    for row=0,2 do
        local textrow=field(33+64*row,64)
        local x=46
        for _,c in utf8.codes(textrow) do
            local w=c<128 and 8 or 16
            cells[#cells+1]={x,195+20*row,w,16}
            x=x+w
        end
        line=line..textrow
    end
    if line=="" then return hide() end
    if key~=last then
        reader.emit{window="event",text=line,speaker=name}
        last=key
    end
    reader.layout("event",{space={480,272},glyphs=cells})
    visible=true
end)
