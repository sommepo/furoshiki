-- reader: title 神咒神威神楽 曙之光 (Kajiri Kamui Kagura)
-- reader: reads Vertical story text in the right-hand panel. Excludes image letters, choices and ruby.
-- reader: version PCSG00172 8F2068D9
-- GO123's PCSG00172 script in 0xDC00/scripts identifies the SJIS formatter.
-- Take the terminated output on return to its story caller, after control
-- codes have been removed, instead of capturing other formatted UI strings.
if reader.build_id ~= "8F2068D9" then error("Expected PCSG00172 8F2068D9") end

local pending, current, visible
local function clear()
    if visible then reader.layout("page",nil) end
    visible=false
end
reader.on_state_loaded(function() pending,current,visible=nil,nil,nil end)
reader.hook(reader.base+0x51869,function(cpu)
    local raw=mem.cstr(cpu.r5,2048)
    pending=raw and text.sjis(raw) or ""
end)

local function make_page(s)
    local cells, chars, col, row = {}, {}, 0, 0
    for _,c in utf8.codes(s) do
        if c==10 then
            col,row=col+1,0
        elseif c>=32 then
            if row>=22 then col,row=col+1,0 end
            chars[#chars+1]=utf8.char(c)
            cells[#cells+1]={459-17*col,4+12*row,12,12}
            row=row+1
        end
    end
    return {text=table.concat(chars),layout={space={480,272},glyphs=cells}}
end

reader.on_frame(function()
    if pending then
        clear()
        current=make_page(pending)
        pending=nil
        if current.text=="" then current=nil end
        if current then reader.emit{window="page",text=current.text} end
    end
    if not current then return end
    if mem.u32(0x81151a10)~=1 then return clear() end
    if not visible then reader.layout("page",current.layout) end
    visible=true
end)
