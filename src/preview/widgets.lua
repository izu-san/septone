local host = ...
local copy, emit, entry = host.copy, host.emit, host.entry
local fonts, imagePath, images = host.fonts, host.imagePath, host.images
local index, invoke, off = host.index, host.invoke, host.off
local playing, refs, report = host.playing, host.refs, host.report
local resolve, result, selectors = host.resolve, host.result, host.selectors
local skin, sources, texts = host.skin, host.sources, host.texts
local timer, unset, values = host.timer, host.unset, host.values

-- Sheets are indexed in row-major order before destination transforms.
local function grid(src)
    for _,key in ipairs({"x","y","w","h"}) do
        local n=src[key] or 0
        if type(n)~="number" or not (n>=-1000000 and n<=1000000) then
            report(entry..": invalid sprite "..key.." for "..tostring(src.id))
            return
        end
    end
    local x,y=src.divx or 1,src.divy or 1
    if math.type(x)~="integer" or math.type(y)~="integer" or
       x<1 or y<1 or x>8192 or y>8192 then
        report(entry..": invalid sprite grid for "..tostring(src.id))
        return
    end
    return x,y
end

local function cycleIndex(src,count)
    local cycle=src.cycle or 0
    if count<=1 or cycle==0 then return 0 end
    if math.type(cycle)~="integer" or cycle<0 or cycle>2147483647 then
        report(entry..": invalid sprite cycle for "..tostring(src.id))
        return 0
    end
    local start=0
    if type(src.timer)=="function" then start=invoke(src.timer)
    elseif src.timer and src.timer~=0 then start=timer(src.timer) end
    if math.type(start)~="integer" or start==off or start>host.clock then return 0 end
    return ((host.clock//1000-start//1000)%cycle)*count//cycle
end

local function cell(src,x,y,index)
    local w=src.w and src.w>=0 and src.w//x or -1
    local h=src.h and src.h>=0 and src.h//y or -1
    return {x=(src.x or 0)+(index%x)*w,y=(src.y or 0)+(index//x)*h,w=w,h=h}
end

local function imageCell(img,set)
    if set then
        local n=type(set.value)=="function" and invoke(set.value) or host.indices[set.ref] or 0
        if math.type(n)~="integer" or n<0 then return end
        img=images[set.images[n+1] or set.images[1]]
    end
    if not img then return end
    local x,y=grid(img)
    if not x then return end
    local groups=set and 1 or img.len or 1
    if groups==0 then groups=1 end
    if math.type(groups)~="integer" or groups<1 or groups>x*y then
        report(entry..": invalid sprite groups for "..tostring(img.id))
        return
    end
    local n=groups>1 and host.indices[img.ref] or 0
    if n<0 then return end
    local count=x*y//groups
    return cell(img,x,y,(n<groups and n or 0)*count+cycleIndex(img,count)),img.src
end

local function sprite(item,action)
    local r=item.rect
    return r.angle,item.pivot,item.blend,item.filter,r.clip_x,r.clip_y,r.clip_w,r.clip_h,r.r,r.g,r.b,r.a,item.graph,item.fit,item.range or 0,item.position or 0,action or 0
end

local sliders=index(skin.slider)
local function firstCell(size, divisions)
    if not size or size < 0 then return -1 end
    return size / math.max(1, divisions or 1)
end

local function field(item, source, key, default)
    local value = source[key]
    if value == nil then return default end
    local number = tonumber(value)
    if number and math.abs(number) <= 1000000 then return number end
    report("Invalid text "..key.." for "..item.id)
    return default
end

local function label(item)
    local definition = texts[item.key] or {}
    local path = fonts[definition.font]
    return {font = path and resolve(path,false,true) or "", size = field(item, definition, "size", 0),
            align = field(item, definition, "align", 0),
            overflow = field(item, definition, "overflow", 0),
            rect = item.rect, filter = item.filter~=0}
end
local function paint(item, text, selected, relative)
    local target=selectors[item.key] or images[item.key] or item.image
    if not result and not playing and target and target.act then host.hits[#host.hits+1]={item=item,target=target} end
    local style = relative or item.label or {}
    local box = relative and style.rect or item.rect
    local x = box.x + (relative and item.x or 0)
    local y = box.y + (relative and item.y or 0)
    local src = item.image or {}
    if playing and item.id=="-110" then src={w=1,h=1} end
    emit(item.id, item.x, item.y, item.w, item.h, text or "", item.path or "",
         src.x or 0, src.y or 0, firstCell(src.w, src.divx), firstCell(src.h, src.divy),
         selected or false, style.align or 0, style.font or "", style.size or 0,
         style.overflow or 0, x, y, box.w, box.h, field(item, box, "r", 255),
         field(item, box, "g", 255), field(item, box, "b", 255),
         field(item, box, "a", 255), style.filter or false,sprite(item,target and target.act))
end

local function observe(item,text,cells)
    local r=item.rect
    local src=item.image
    local path=""
    if item.rows or item.group then
        return item.observe(item.id,"","",0,0,0,0,255,255,255,0,{0,0,-1,-1})
    elseif item.key==-100 and host.metadata then
        cells={0,0,host.metadata.stageWidth,host.metadata.stageHeight}
    elseif tostring(item.key)=="-110" then
        cells={0,0,1,1}
    elseif src and not cells and not sliders[item.key] then
        if not item.path then return end
        path=item.path
        cells={src.x or 0,src.y or 0,src.w or -1,src.h or -1}
    end
    item.observe(item.id,text or "",path,item.x,item.y,item.w,item.h,
                 r.r,r.g,r.b,r.a,cells or {0,0,-1,-1})
end

local function digits(item,value)
    local n=value.sample
    if n==nil then n=refs[value.ref] end
    if math.type(n)=="float" then n=math.tointeger(math.modf(n)) end
    if math.type(n)~="integer" or n<=unset or n>=2147483647 or
       (n<0 and value.sample==nil and value.ref~=12) or not sources[value.src] then return end
    local x,y=grid(value)
    if not x then return end
    local count=x*y
    local stride=count%24==0 and 24 or count%10==0 and 10 or 11
    local slots=value.digit or 0
    if count%stride~=0 or math.type(slots)~="integer" or slots<1 or slots>64 then
        report(entry..": invalid digit sheet for "..item.id)
        return
    end
    local signed=stride==24
    local base=cycleIndex(value,count//stride)*stride+(signed and n<0 and 12 or 0)
    local padding=signed and (value.zeropadding or 0) or (stride==11 and 2 or value.padding or 0)
    local symbols=tostring(math.abs(n))
    if padding>0 then
        symbols=string.rep(padding==2 and stride~=10 and "B" or "0",math.max(0,slots-#symbols))..symbols
        if signed then symbols="S"..symbols:sub(-slots):sub(2) end
    elseif signed then symbols="S"..symbols end
    symbols=symbols:sub(-slots)
    local align=value.align or 0
    local pad=(slots-#symbols)*(align==0 and 1 or align==1 and 0 or .5)
    local cells=item.observe and {}
    if cells then
        for i=1,slots-#symbols do
            table.insert(cells,0)
            table.insert(cells,0)
            table.insert(cells,-1)
            table.insert(cells,-1)
        end
    end
    for i=1,#symbols do
        local ch=symbols:sub(i,i)
        local digit=copy(item)
        digit.x=item.x+(pad+i-1)*(item.w+(value.space or 0))
        digit.image=cell(value,x,y,base+(tonumber(ch) or (ch=="S" and 11 or 10)))
        digit.path=imagePath(sources[value.src])
        if cells then
            local c=digit.image
            table.insert(cells,c.x)
            table.insert(cells,c.y)
            table.insert(cells,c.w)
            table.insert(cells,c.h)
        end
        if not digit.path and (playing or result) then
            report("Missing digit sheet for "..item.id)
            return
        end
        if item.rect.a>0 then paint(digit) end
    end
    if cells then observe(item,tostring(n),cells) end
end

local function widget(item,text)
    local value=values[item.key]
    if value then
        if (playing or result) and type(value.value)=="function" then
            value=copy(value)
            value.sample=invoke(value.value)
            if not value.digit and item.rect.a==0 then return end
        end
        if (playing or result) and (value.ref==153 or value.ref==172 or value.ref==175 or value.ref==178) then
            value.sample=refs[value.ref]
        end
        return digits(item,value)
    end
    local set=selectors[item.key]
    if not item.image and not set then
        if item.observe and (playing or result or item.ref or tostring(item.key)=="-110" or item.key==-100) then observe(item,text) end
        if item.rect.a>0 then paint(item,text) end
        return
    end
    local img,src=imageCell(item.image,set)
    if not img then return end
    local part=copy(item)
    part.image,part.path=img,imagePath(sources[src])
    if part.observe then observe(part,text) end
    if part.rect.a>0 then paint(part,text) end
end

host.cell, host.cycleIndex, host.digits = cell, cycleIndex, digits
host.grid, host.imageCell = grid, imageCell
host.label, host.observe, host.paint = label, observe, paint
host.sliders, host.widget = sliders, widget
