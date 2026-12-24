local host = ...
local active, api, chosen = host.active, host.api, host.chosen
local configure, copy, dispatch = host.configure, host.copy, host.dispatch
local entry, events, flags = host.entry, host.events, host.flags
local inspect, invoke, off = host.inspect, host.invoke, host.off
local playing, resolve, result = host.playing, host.resolve, host.result
local run, scene, shifts = host.run, host.scene, host.shifts
local validateHeader = host.validateHeader

-- Relaxed Decide data uses legacy label bytes, line comments and adjacent
-- objects. Parse data only. Never expose this reader to skin chunks.
local function decide()
    local file <close> = assert(io.open(assert(resolve(entry)),"rb"))
    local raw=assert(file:read(4194305))
    assert(#raw<=4194304,"oversized Decide skin")
    local pos, budget=1,100000
    local function peek()
        repeat
            pos=raw:find("%S",pos) or #raw+1
            if raw:sub(pos,pos+1)~="//" then return raw:sub(pos,pos) end
            pos=raw:find("\n",pos,true) or #raw+1
        until false
    end
    local function quoted()
        assert(peek()=='"',"expected Decide string at byte "..pos)
        local start=pos+1
        pos=start
        while true do
            local i=assert(raw:find('["\\]',pos),"unterminated Decide string")
            if raw:sub(i,i)=='"' then
                pos=i+1
                return raw:sub(start,i-1)
            end
            pos=i+2
        end
    end
    local function read(depth)
        budget=budget-1
        assert(depth<=32 and budget>=0,"Decide structure limit")
        local c=peek()
        if c=='"' then return quoted() end
        if c=="{" or c=="[" then
            local t,close={},c=="{" and "}" or "]"
            pos=pos+1
            while peek()~=close do
                local key=#t+1
                if c=="{" then
                    key=quoted()
                    assert(peek()==":","expected Decide colon at byte "..pos)
                    pos=pos+1
                end
                t[key]=read(depth+1)
                local next=peek()
                if next=="," then pos=pos+1
                elseif next~=close and next~="{" then error("expected Decide separator at byte "..pos) end
            end
            pos=pos+1
            return t
        end
        local token=assert(raw:match("^[%w.+%-]+",pos),"invalid Decide value at byte "..pos)
        pos=pos+#token
        if token=="true" or token=="false" then return token=="true" end
        return assert(tonumber(token),"invalid Decide number at byte "..pos)
    end
    local data=read(0)
    assert(peek()=="","trailing Decide data")
    for _,key in ipairs({"input","scene","fadeout"}) do
        local n=data[key]
        assert(n==nil or (math.type(n)=="integer" and n>=0 and n<=2147483647),"invalid Decide time "..key)
    end
    assert(data.type==nil or data.type==6,"invalid Decide type")
    return data
end

if playing or result then flags[32],flags[160]=true,true end
if configure then configure("begin") end
local json=entry:lower():match("%.json$")
local header = json and decide() or run()
if inspect then
    configure("type",assert(math.tointeger(header.type)))
    return
end
if validateHeader then assert(header.type==scene,"wrong scene type") end
local choices = {}
for _, property in ipairs(header.property or {}) do
    if property.item and property.item[1] then
        local op=property.item[1].op
        if configure and op then
            configure("property",property.name)
            for _,v in ipairs(property.item) do
                if v.op then configure("item",property.name,v.op,v.name or v.op) end
            end
            op=tonumber((configure("choose",property.name)))
        end
        choices[property.name]=op
    end
end
for _, id in pairs(choices) do chosen[id] = true end
local files,selected={},{}
if configure then
    for _,item in ipairs(header.filepath or {}) do
        local file=configure("file",item.name,item.path)
        if file then files[item.name],selected[item.path]=file,file end
    end
end
local offsets = {}
for _, item in ipairs(header.offset or {}) do
    local o={x=0, y=0, w=0, h=0, r=0, g=0, b=0, a=0}
    offsets[item.name]=o
    if configure then
        for _,component in ipairs{"x","y","w","h","r","a"} do
            if item[component] then o[component]=tonumber((configure("offset",item.name,component))) end
        end
        if item.id then shifts[item.id]=copy(o) end
    end
end
local config = api("skin_config", {option = choices, offset = offsets, file_path = files, get_path = function(path)
    if selected[path] then return (path:match("^.*/") or "")..selected[path] end
    if playing and path:sub(-5)=="*.png" then
        local file=resolve(path,true)
        if file then return (configure and path:match("^.*/") or "")..file:match("[^/]+$") end
    end
    return path end})
local skin = json and header or run(config)
local function index(entries, field)
    local result = {}
    for _, item in ipairs(entries or {}) do result[item.id] = field and item[field] or item end
    return result
end
local sources = index(skin.source, "path")
local paths={}
if playing then
    for _, source in pairs(sources) do
        if type(source) == "string" then
            paths[source] = resolve(source, true, false, true) or false
        end
    end
end
local function imagePath(source)
    if not source then return nil end
    if paths[source]==nil then paths[source]=resolve(source,true) or false end
    return paths[source] or nil
end
local images = index(skin.image)
local sets = index(skin.imageset, "images")
local selectors = index(skin.imageset)
local values = index(skin.value)
local fonts = index(skin.font, "path")
local texts = index(skin.text)

local custom = skin.customTimers or {}
local order = {}
for _,t in ipairs(custom) do
    assert(math.type(t.id)=="integer" and t.id>=10000 and t.id<=19999,"invalid custom timer")
    if t.timer then active[t.id]=true end
end
for _,e in ipairs(skin.customEvents or {}) do
    if e.id>=1000 and e.id<=1999 then
        if not events[e.id] then order[#order+1]=e.id end
        events[e.id]={action=e.action,condition=e.condition,interval=e.minInterval or 0}
    end
end
table.sort(order)
table.sort(custom,function(a,b) return a.id<b.id end)
local function tick()
    for _,t in ipairs(custom) do
        if t.timer then
            local value=invoke(t.timer)
            host.timers[t.id]=math.type(value)=="integer" and value>=0 and value or off
        end
    end
    for _,id in ipairs(order) do
        local e=events[id]
        if e.condition and invoke(e.condition) and (not e.last or host.clock-e.last>=1000*e.interval) then
            invoke(dispatch,id)
        end
    end
end

host.fonts, host.header, host.imagePath = fonts, header, imagePath
host.images, host.index, host.selectors = images, index, selectors
host.sets, host.skin, host.sources = sets, skin, sources
host.texts, host.tick, host.values = texts, tick, values
