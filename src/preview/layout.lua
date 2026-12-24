local host = ...
local copy, deciding, entry = host.copy, host.deciding, host.entry
local imagePath, images, invoke = host.imagePath, host.images, host.invoke
local off, offset, option = host.off, host.offset, host.option
local playing, report, result = host.playing, host.report, host.result
local sources, timer = host.sources, host.timer

local channels = {"x","y","w","h","r","g","b","a","angle"}
local clips={"clip_x","clip_y","clip_w","clip_h"}
local function layout(destination, id, rows)
    local rect = {h=(deciding or playing or result) and 0 or nil,time=0,angle=0,r=255,g=255,b=255,a=255}
    -- List geometry comes from its rows. The destination gates the group.
    if rows then rect.x,rect.y,rect.w,rect.h=0,0,1,1 end
    local frames, acc = {}, 0
    local function attribute(key)
        local n=destination[key]
        if n==nil then return 0 end
        if type(n)=="number" and math.tointeger(n) and n>=-1000000 and n<=1000000 then
            return math.tointeger(n)
        end
        report(entry..": invalid "..key.." for "..tostring(id))
        return 0
    end
    local blend=attribute("blend")
    if blend~=0 and blend~=1 and blend~=2 and blend~=3 and blend~=4 and blend~=9 then
        report(entry..": unsupported blend "..blend.." for "..tostring(id))
    end
    if blend==3 then
        report(entry..": blend 3 draws additively without subtracting the preceding batch for "..tostring(id))
    end
    local keys=destination.dst or (rows and {{}})
    assert(#keys<=4096,"too many destination frames")
    local loop=destination.loop or 0
    assert(type(loop)=="number" and loop>=-1 and loop<=2147483647,"invalid loop")
    for _, frame in ipairs(keys) do
        rect=copy(rect)
        for key, value in pairs(frame) do
            if playing and (key=="x" or key=="y" or key=="w" or key=="h") then value=math.modf(value) end
            rect[key]=value
        end
        if acc==0 then acc=rect.acc or 0 end
        assert(type(rect.time)=="number" and rect.time>=0 and rect.time<=2147483647,"invalid frame time")
        rect.time=math.floor(rect.time)
        local i=#frames+1
        while i>1 and frames[i-1].time>rect.time do frames[i]=frames[i-1]; i=i-1 end
        frames[i]=rect
    end
    local first=frames[1]
    assert(first and first.x and first.y and first.w and first.h, "incomplete destination " .. tostring(id))
    for _,frame in ipairs(frames) do
        for _,key in ipairs(clips) do
            local n=frame[key] or 0
            assert(type(n)=="number" and n>=-1000000 and n<=1000000,"invalid "..key.." for "..tostring(id))
        end
        for _,key in ipairs(channels) do
            assert(type(frame[key])=="number" and frame[key]>=-1000000 and frame[key]<=1000000,
                   "invalid "..key.." for "..tostring(id))
        end
    end
    local image = images[id]
    local path = image and sources[image.src]
    local offsets={}
    for _,key in ipairs(destination.offsets or {}) do offsets[key]=true end
    if destination.offset then offsets[destination.offset]=true end
    return {key=id,id=tostring(id),frames=frames,rect=copy(rect),acc=acc,loop=math.floor(loop),
            path=imagePath(path),image=image,op=destination.op,offsets=offsets,
            pivot=attribute("center"),blend=blend,filter=attribute("filter"),
            center=destination.offsetcenter or 0,draw=destination.draw,timer=destination.timer}
end

local noOptions = {}
local function visible(item, includeTransparent)
    local start = 0
    if type(item.timer)=="function" then start=invoke(item.timer)
    elseif item.timer and item.timer~=0 then start=timer(item.timer) end
    if math.type(start)~="integer" or start==off then return false end
    local time = deciding and (host.clock-start)//1000 or host.clock//1000 - start//1000
    local frames, loop = item.frames, item.loop
    local last = frames[#frames].time
    if loop==-1 then
        if time>last then return false end
    elseif last>0 and time>loop then
        time = last==loop and loop or loop+(time-loop)%math.abs(last-loop)
    end
    if last==0 and loop>=0 then time=math.min(time,0) end
    if time<frames[1].time then return false end
    if item.op and type(item.op)~="table" then return false end
    -- Only the local selector may bypass the online destination gate.
    if host.localRivals and item.key=="rivaldata_miss_count" then return false end
    for _,id in ipairs(item.op or noOptions) do
        if id==51 and host.localRivals and item.localSelector then id=0 end
        if type(id)~="number" or (id~=0 and option(math.abs(id))~=(id>0)) then return false end
    end
    if item.draw and not invoke(item.draw) then return false end
    local i = time>last and 1 or #frames
    while i>1 and frames[i].time>time do i=i-1 end
    local a,b,r = frames[i],frames[i+1],item.rect
    local rate=0
    if b and time<=last and item.acc~=3 then
        rate=(time-a.time)/(b.time-a.time)
        if item.acc==1 then rate=rate*rate elseif item.acc==2 then rate=rate*(2-rate) end
    end
    if rate==0 then
        r.x,r.y,r.w,r.h=a.x,a.y,a.w,a.h
        r.r,r.g,r.b,r.a,r.angle=a.r,a.g,a.b,a.a,a.angle
    else
        for _,key in ipairs(channels) do
            r[key]=a[key]+(b[key]-a[key])*rate
        end
    end
    r.angle=math.modf(r.angle)
    local clipped=a.clip_x and a.clip_y and a.clip_w and a.clip_h
    -- Fields inherit in declaration order. The next chronological key
    -- may have no clip, in which case SkinObject holds the current one.
    local interpolate=rate~=0 and b.clip_x and b.clip_y and b.clip_w and b.clip_h
    if clipped then
        for _,key in ipairs(clips) do
            r[key]=interpolate and a[key]+(b[key]-a[key])*rate or a[key]
        end
    else
        r.clip_x,r.clip_y,r.clip_w,r.clip_h=0,0,0,0
    end
    for key in pairs(item.offsets) do
        local o,c=offset(key),item.center
        if c<1 or c>9 then c=5 end
        local dx,dy=o.x-o.w*((c-1)%3)/2,o.y-o.h*((c-1)//3)/2
        r.x,r.y=r.x+dx,r.y+dy
        if clipped then
            r.clip_x,r.clip_y=r.clip_x+dx,r.clip_y+dy
            r.clip_w,r.clip_h=r.clip_w+o.w,r.clip_h+o.h
        end
        r.angle=r.angle+o.r
        r.w,r.h,r.a=r.w+o.w,r.h+o.h,r.a+o.a
    end
    item.x,item.y,item.w,item.h=r.x,r.y,r.w,r.h
    return r.a>0 or includeTransparent
end

host.layout, host.visible = layout, visible
