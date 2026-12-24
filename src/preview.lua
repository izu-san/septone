-- Host privileges stay in this chunk. Skin chunks share a separate environment.
local entry, resolve, emit, snapshot, regular, ex, bp, bestEx, bestBp, depthAtStart, barMovedUs, breaks, randomDecoration,bestCombo,expected,configure,inspect,catalogued = ...
local songs = {"First Light \u{671d}", "Afterglow \u{5915}", "Favorites \u{661f}"}
local current = 1
local parents = {}
local function append(list, label)
    local child = list[label]
    if not child then
        child = {}
        list[label] = child
        list[#list + 1] = label
    end
    return child
end

local function descend()
    parents[#parents + 1] = {songs, current}
    songs, current = songs[songs[current]], 1
end

local function validDigest(value)
    return value and (#value == 32 or #value == 64) and not value:find("[^0-9a-f]")
end

local function decodePath(value)
    if value == "-" then return nil end
    assert(#value <= 8190 and #value % 2 == 0 and not value:find("[^0-9a-f]"),
           "invalid chart path encoding")
    local path = value:gsub("..", function(pair) return string.char(tonumber(pair, 16)) end)
    assert(path:sub(1, 1) == "/" and not path:find("%z"), "invalid chart path")
    return path
end

local function restore()
    local file <close> = io.open(snapshot .. ".cursor", "rb")
    if not file then return end
    local data = file:read(2049)
    if not data or #data > 2048 then return end
    local name, level, digest, occurrence =
        data:match("^([^%c]+)\t([^%c]*)\t([^%c]*)\t(%d+)$")
    if not name or not songs[name] then return end
    local n = tonumber(occurrence)
    if digest == "" then
        if n ~= 0 then return end
    elseif level == "" or not validDigest(digest) or n < 1 or n > 200000 then
        return
    end
    for i, value in ipairs(songs) do
        if value == name then current = i; break end
    end
    if level == "" then return end
    descend()
    if not songs[level] then return end
    for i, value in ipairs(songs) do
        if value == level then current = i; break end
    end
    if digest == "" then return end
    descend()
    for i, chart in ipairs(songs.charts) do
        if chart.digest == digest and chart.occurrence == n then current = i; break end
    end
end

local live = snapshot ~= "" and not catalogued
local function position()
    if not live then return end
    local fields = {"", "", "", "0"}
    for i, parent in ipairs(parents) do fields[i] = parent[1][parent[2]] end
    if #parents < 2 then
        fields[#parents + 1] = songs[current]
    else
        local chart = songs.charts[current]
        fields[3], fields[4] = chart.digest, chart.occurrence
    end
    return table.concat(fields, "\t")
end

if snapshot ~= "" then
    local file <close> = assert(io.open(snapshot, "rb"))
    local limit = 64 * 1024 * 1024
    local data = assert(file:read(limit + 1), "empty table snapshot")
    assert(#data <= limit and data:sub(-1) == "\n" and utf8.len(data), "invalid table snapshot")
    songs = {}
    local count = 0
    for line in data:gmatch("([^\n]*)\n") do
        count = count + 1
        local name, level, title, digest, path =
            line:match("^([^%c]+)\t([^%c]+)\t([^%c]+)\t([^%c]+)\t([^%c]+)$")
        assert(count <= 200000 and name and #name <= 512 and #level <= 512,
               "invalid table row " .. count)
        local tracks = append(append(songs, name), level)
        assert(validDigest(digest) and #title <= 502, "invalid chart row " .. count)
        tracks.charts = tracks.charts or {}
        tracks.counts = tracks.counts or {}
        local n = (tracks.counts[digest] or 0) + 1
        tracks.counts[digest] = n
        local row = {digest=digest, occurrence=n}
        if path:sub(1,7) == "course:" then
            assert(#path > 7 and #path <= 600007, "invalid course row")
            row.course = path:sub(8)
            row.missing = row.course:find('"-"', 1, true) ~= nil
        else
            if path:sub(1,6) == "table:" then
                row.path = assert(decodePath(path:sub(7)), "missing table path")
            else
                row.path = decodePath(path)
            end
        end
        tracks.charts[#tracks + 1] = row
        tracks[#tracks + 1] = title
        if catalogued then
            tracks.ordinals=tracks.ordinals or {}
            tracks.ordinals[#tracks]=count
        end
    end
    if live then restore() end
    for i=1,depthAtStart do
        assert(#parents<2 and songs[songs[current]], "invalid initial folder depth")
        descend()
    end
end

local function folder(n)
    if snapshot == "" then return n == 3 end
    return #parents < 2
end

local targets = {"RANK A-", "RANK A", "RANK A+", "RANK AA-", "RANK AA",
                 "RANK AA+", "RANK AAA-", "RANK AAA", "RANK AAA+", "RANK MAX-",
                 "MAX", "NEXT RANK"}
local metadata, opponent, localRivals
local rankTarget=27
local function targetName(offset)
    local index=(rankTarget-17+offset)%(opponent and 13 or 12)+1
    return targets[index] or "RIVAL "..opponent
end
local function selectionText(id)
    if id==10 or id==12 then return songs[current] end
    if metadata then
        if id==13 then return metadata.genre end
        if id==14 then return metadata.artist end
        if id==15 then return metadata.subartist end
        if id==16 then
            return metadata.artist..(metadata.subartist~="" and " "..metadata.subartist or "")
        end
    end
    if id==1000 then
        local path="Root > "
        for _,parent in ipairs(parents) do path=path..parent[1][parent[2]].." > " end
        return path
    end
    if id==1 then return opponent or "" end
    if id==3 then return targetName(0) end
    if type(id)=="number" and id>=200 and id<=219 then
        return targetName(id-(id<210 and 210 or 209))
    end
    return ""
end

local chosen, flags = {}, {}
local panel = 0
local function option(id)
    if id >= 21 and id <= 23 then return id == panel + 20 end
    if flags[id]~=nil then return flags[id] end
    if chosen[id] then return true end
    return (id == 1 and folder(current)) or (id == 2 and not folder(current))
end

-- Repeated frame callbacks must not flood stderr or grow the cache unboundedly.
local reported, remaining = {}, 256
local function report(message)
    if remaining==0 then return end
    message=tostring(message):sub(1,2048)
    if reported[message] then return end
    reported[message]=true
    remaining=remaining-1
    io.stderr:write(message,"\n")
    if remaining==0 then io.stderr:write(entry, ": further diagnostics suppressed\n") end
end

local function unsupported(name, source)
    return function()
        local message = (source or "") .. "unsupported call " .. name
        report(debug.traceback(message, 2))
        error(message, 2)
    end
end

local function api(name, fields)
    return setmetatable(fields or {}, {__index = function(_, key)
        report(debug.getinfo(2, "S").source .. ": unsupported call or field " .. name .. "." .. tostring(key))
        return nil
    end})
end

local function open(path, mode)
    if mode == "w" then
        return api("file", {write = function(self) return self end, close = function() return true end})
    end
    if mode and mode ~= "r" and mode ~= "rb" then return nil, "read only" end
    local file = resolve(path)
    if not file then return nil, "invalid skin path" end
    local handle = assert(io.open(file, "rb"))
    local function read(_, format)
        local value = handle:read(format or "l")
        if value and (not format or format == "l" or format == "*l") then
            return (value:gsub("\r$", ""))
        end
        return value
    end
    return api("file", {
        lines = function(_, format) return function() return read(nil, format) end end,
        read = read,
        close = function() return handle:close() end
    })
end

string.dump = unsupported("string.dump")
local function copy(library)
    local result = {}
    for k, v in pairs(library) do result[k] = v end
    return result
end

-- Module caches and globals belong to one pass only.
local off, unset = math.mininteger, -2147483648
local timers, events, active, hits, shifts = {}, {}, {}, {}, {}
local refs, indices, clock, depth, pending = {}, {}, 0, 0
local gaugeType, gaugeLevel = 0, 0
local result = expected==7 or expected==15 or (expected<0 and (entry == "result.luaskin" or entry == "courseResult.luaskin"))
local playing = expected==0 or (expected<0 and entry == "play7ac.luaskin")
local deciding = expected==6 or entry == "decide.json"
if result then refs = {[425]=breaks,[71]=ex,[101]=ex,[177]=bp,[170]=bestEx,[176]=bestBp}
elseif not playing and not deciding then timers[11] = barMovedUs end

local function container(f,n)
    if not folder(n) then return false end
    local name=songs[n]
    if parents[1] then name=parents[1][1][parents[1][2]].."\t"..name end
    return f.containers[name]
end
-- Consume completed neighbor summaries in bounded batches. A level stays
-- empty until its last chart has been checked. Changing the history
-- generation invalidates both completed and in-flight distributions.
local distributions={}
local generation
local function distribution(f,n)
    if #parents~=1 or not folder(n) or container(f,n) then return end
    local level=songs[songs[n]]
    if not level then return end
    if generation~=f.generation then generation,distributions=f.generation,{} end
    local stats=distributions[level]
    if not stats then
        stats={next=1,count=0,lamps={}}
        distributions[level]=stats
    end
    local function add(lamp)
        stats.count=stats.count+1
        stats.lamps[lamp]=(stats.lamps[lamp] or 0)+1
    end
    while stats.next<=#level do
        local i=stats.next
        if level.ordinals then
            local entry=f.catalog[level.ordinals[i]]
            if entry and not entry.missing then add(entry.lamp) end
        else
            local chart=level.charts[i]
            if chart.path and chart.digest then
                local bar=f.bars[chart.path]
                if not bar or bar.digest~=chart.digest then
                    if not f.seen[chart.path] and #f.requests<128 then
                        f.seen[chart.path]=true
                        table.insert(f.requests,chart.path)
                        table.insert(f.requests,chart.digest)
                    end
                    return
                end
                if bar.available then add(bar.lamp) end
            end
        end
        stats.next=i+1
    end
    return stats
end
local function settings(f)
    opponent=f.selectedRival or f.opponent
    localRivals,rankTarget=f.rivalsAvailable,f.rankTarget
    refs[271]=f.target
    if not (playing or result or deciding) then
        local goal=rankTarget==29 and f.target or nil
        refs[121],refs[151]=goal,goal
        refs[153]=goal and f.comparison>=0 and f.comparison-goal or nil
    end
    clock=f.us
    for slot=0,3 do
        local base=slot==0 and 196 or 1193+3*slot
        local exists=f.slots & (1<<slot) ~= 0
        local saved=f.saved & (1<<slot) ~= 0
        local selectable=result or (not playing and not deciding and not folder(current) and
            not (live and songs.charts[current].course))
        flags[base]=selectable and not exists
        flags[base+1],flags[base+2]=selectable and exists and not saved,result and saved
        flags[1205+slot]=f.selectedSlot==slot
    end
    gaugeType,gaugeLevel=f.gaugeType,f.level
    refs[341]=f.bottom
    flags[41],flags[40]=f.bga,not f.bga
    indices = {[42]=f.mode,[40]=f.gauge,[55]=f.fix,[78]=f.shift,[341]=f.bottom,
               [330]=f.sudden and 1 or 0,[331]=f.lifted and 1 or 0,
               [72]=f.autoBga and 1 or f.bga and 0 or 2,[75]=f.autoTiming and 1 or 0}
    if not (playing or result or deciding) then
        if folder(current) and not f.retained then indices[89],indices[90],indices[55]=-1,-1,-1 end
        flags[50],flags[51],flags[192]=true,false,true
        flags[624],flags[625]=not opponent,opponent~=nil
        indices[371]=-1
        for id=21,29 do refs[id]=f[id] end
        local indexed=songs.ordinals and f.catalog[songs.ordinals[current]]
        if indexed then
            f.chart=not indexed.missing and indexed
            f.lamp=indexed.lamp
        end
        local score=indexed or f
        -- Direct entry can return to a container while the player resource
        -- still exposes the chart. Indexed rows keep their own metadata.
        local resource=f.retained and folder(current) and f.chart
        local data=resource or (not folder(current) and f.chart)
        metadata=data
        flags[191]=data and data.stage or false
        flags[190]=not flags[191]
        flags[160]=not not data
        for rank=0,4 do flags[180+rank]=data and data.rank==rank or false end
        for _,id in ipairs{74,90,91,1163,1164} do
            refs[id]=data and data[id] or nil
        end
        local analyzed=resource or data and songs.loaded and songs.loaded[current]
        for _,id in ipairs{92,350,351,352,353,360,362,364,368} do
            refs[id]=analyzed and data[id] or nil
        end
        refs[30],refs[31],refs[333]=f.totalPlays,f.totalClears,f.totalNotes
        refs[17]=f.playtime and f.playtime//3600
        refs[18]=f.playtime and f.playtime//60%60
        refs[19]=f.playtime and f.playtime%60
        refs[300]=nil
        refs[77],refs[78],refs[79]=score.plays,score.clears,score.plays-score.clears
        indices[370],refs[370]=score.best>=0 and f.lamp or -1,f.lamp
        refs[71],refs[101],refs[76],refs[177]=score.best,score.best,score.minimum,score.minimum
        for id=80,84 do refs[id]=score.best>=0 and score[id] or -1 end
        refs[75]=score.recordCombo
        refs[420]=score.best>=0 and score.empty or nil
        refs[423],refs[424]=score.early,score.late
        refs[425]=score.best>=0 and score[83]+score[84] or nil
        local rated=score.best>=0 and data and score.scoreRank
        for i=0,7 do flags[200+i]=rated==i end
        refs[102]=rated and score.rateWhole or nil
        refs[103]=rated and score.rateFraction or nil
    end
    for i=1,7 do indices[300+i]=(f.assist >> (i-1)) & 1 end
    refs[12],refs[310],refs[311]=f.offset,f.speed//100,f.speed%100
    refs[312],refs[313]=f.duration,f.duration*3//5
end
local function number(id)
    local n = refs[id]
    if id==368 and not n and not (playing or result or deciding) then return unset end
    if result and id==370 and refs.unsaved then return 0 end
    if id == 170 then return math.max(0,n or 0) end
    if id==271 or id==371 or id==283 or id==284 or id==71 or id==76 or (id>=80 and id<=84) or id == 101 or id == 177 or id == 176 or id==107 or id==407 or id==74 or id==75 then return n and n >= 0 and n or unset end
    return n or 0
end
local function timer(id) return timers[id] or off end
local function elapsed(id, divisor)
    local start = timer(id)
    if start == off then return -1 end
    local dt = clock - start
    return dt < 0 and -((-dt)//divisor) or dt//divisor
end
local function setTimer(id, start)
    assert(math.type(id)=="integer" and id>=10000 and id<=19999,"protected timer")
    assert(math.type(start)=="integer" and (start==off or start>=0),"invalid timer start")
    if not active[id] then timers[id]=start end
    return true
end
local function invoke(fn,...)
    local ok, value = pcall(fn,...)
    if ok then return value end
    report(entry .. ": " .. tostring(value))
end
local function dispatch(id,a,b)
    assert(depth<16,"skin event recursion limit")
    local event = events[id]
    local fn = event and event.action or id
    if type(fn)=="function" then
        depth=depth+1
        local ok,err=pcall(fn,a or 0,b or 0)
        depth=depth-1
        if not ok then error(err,0) end
    else error("unsupported skin event "..tostring(fn),2) end
    if event then event.last=clock end
    return true
end
local function offset(id)
    return shifts[id] or {x=0,y=0,w=0,h=0,r=0,a=0}
end
local function run(config)
    local state = api("main_state", {
        option = option, offset = function(id) return copy(offset(id)) end,
        select_pressed = function() return panel == 2 or panel == 3 end,
        start_pressed = function() return panel == 1 or panel == 3 end,
        text = selectionText,
        number = number, event_index = function(id) return indices[id] or 0 end,
        exscore = function() return math.max(0,refs[101] or 0) end,
        gauge = function() return playing and gaugeLevel or 0 end,
        gauge_type = function() return playing and gaugeType or 0 end,
        timer_off_value = off, timer = timer, set_timer = setTimer, event_exec = dispatch,
        timer_is_on = function(id) return timer(id)~=off end,
        timer_is_off = function(id) return timer(id)==off end,
        timer_elapsed = function(id) return elapsed(id,1) end,
        timer_elapsed_ms = function(id) return elapsed(id,1000) end,
        timer_elapsed_seconds = function(id) return timer(id)==off and -1 or elapsed(id,1)/1e6 end,
        time = function() return clock end
    })

    local env = {
        skin_config = config, coroutine = api("coroutine"),
        xpcall = function(fn, handler, ...)
            return xpcall(fn, function(message)
                report(message)
                return handler(message)
            end, ...)
        end,
        assert = assert, error = error, ipairs = ipairs, pairs = pairs, next = next,
        pcall = function(...)
            local result = table.pack(pcall(...))
            if not result[1] then report(result[2]) end
            return table.unpack(result, 1, result.n)
        end, select = select, tonumber = tonumber, tostring = tostring,
        type = type, math = copy(math), string = copy(string), table = copy(table), utf8 = copy(utf8),
        io = api("io", {open = open}), os = api("os",{clock=function() return clock/1000000 end}), luajava = api("luajava"),
        debug = api("debug"), package = api("package"),
        load = unsupported("load"), loadfile = unsupported("loadfile"),
        loadstring = unsupported("loadstring"), unpack = table.unpack
    }
    for _, name in ipairs({"print", "setmetatable", "getmetatable", "rawget", "rawset",
                           "collectgarbage", "warn", "rawlen", "rawequal", "getfenv", "setfenv"}) do
        env[name] = unsupported(name)
    end
    if randomDecoration then
        env.math.random=function(...)
            if select("#",...)==0 then return math.random() end
            return randomDecoration(...)
        end
    end
    env._G = env

    local function execute(path)
        local file = resolve(path)
        if not file then error("invalid skin file: " .. path, 2) end
        local value = assert(loadfile(file, "t", env))()
        return value
    end
    env.dofile = execute
    local modules = {main_state = state, event_util = api("event_util"), timer_util = api("timer_util")}
    function env.require(name)
        if modules[name] == nil then
            modules[name] = execute((name:gsub("%.", "/")) .. ".lua") or true
        end
        return modules[name]
    end

    return execute(entry)
end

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
if expected>=0 then assert(header.type==expected,"wrong scene type") end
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
            timers[t.id]=math.type(value)=="integer" and value>=0 and value or off
        end
    end
    for _,id in ipairs(order) do
        local e=events[id]
        if e.condition and invoke(e.condition) and (not e.last or clock-e.last>=1000*e.interval) then
            invoke(dispatch,id)
        end
    end
end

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

local function visible(item, includeTransparent)
    local start = 0
    if type(item.timer)=="function" then start=invoke(item.timer)
    elseif item.timer and item.timer~=0 then start=timer(item.timer) end
    if math.type(start)~="integer" or start==off then return false end
    local time = deciding and (clock-start)//1000 or clock//1000 - start//1000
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
    if localRivals and item.key=="rivaldata_miss_count" then return false end
    for _,id in ipairs(item.op or {}) do
        if id==51 and localRivals and item.localSelector then id=0 end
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
    for _,key in ipairs(channels) do
        r[key]=rate==0 and a[key] or a[key]+(b[key]-a[key])*rate
    end
    r.angle=math.modf(r.angle)
    local clipped=a.clip_x and a.clip_y and a.clip_w and a.clip_h
    -- Fields inherit in declaration order. The next chronological key
    -- may have no clip, in which case SkinObject holds the current one.
    local interpolate=rate~=0 and b.clip_x and b.clip_y and b.clip_w and b.clip_h
    for _,key in ipairs(clips) do
        r[key]=clipped and (interpolate and a[key]+(b[key]-a[key])*rate or a[key]) or 0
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
    if math.type(start)~="integer" or start==off or start>clock then return 0 end
    return ((clock//1000-start//1000)%cycle)*count//cycle
end

local function cell(src,x,y,index)
    local w=src.w and src.w>=0 and src.w//x or -1
    local h=src.h and src.h>=0 and src.h//y or -1
    return {x=(src.x or 0)+(index%x)*w,y=(src.y or 0)+(index//x)*h,w=w,h=h}
end

local function imageCell(img,set)
    if set then
        local n=type(set.value)=="function" and invoke(set.value) or indices[set.ref] or 0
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
    local n=groups>1 and indices[img.ref] or 0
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
    if not result and not playing and target and target.act then hits[#hits+1]={item=item,target=target} end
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
    elseif item.key==-100 and metadata then
        cells={0,0,metadata.stageWidth,metadata.stageHeight}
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

if playing or result or deciding then
    local items = {}
    local notes = playing and skin.note
    local laneHeight = notes and notes.dst[1].h or 0
    local judges = {}
    local graphs = index(skin.gaugegraph)
    local distributions=index(skin.judgegraph)
    local timings=index(skin.timingdistributiongraph)
    local bars = index(skin.graph)
    local lifts = index(skin.liftCover)
    local function slider(item,src,f)
        if item.observe then observe(item,"",{0,0,-1,-1}) end
        if item.rect.a<=0 then return end
        local part=copy(item)
        part.image,part.path=imageCell(src),imagePath(sources[src.src])
        if not part.image or not part.path then return end
        if lifts[item.key] then
            local line=src.disapearLine or 0
            if item.y+item.h<=line then return end
            part.rect=copy(item.rect)
            part.rect.clip_x,part.rect.clip_y=item.x,line
            part.rect.clip_w,part.rect.clip_h=item.w,item.y+item.h-line
        else
            local rate=src.type==5 and f.cover*(1-f.lift) or src.type==6 and f.progress or 0
            if src.type==6 then part.range,part.position=src.range or 0,rate
            else part.y=item.y-(src.range or 0)*rate end
        end
        paint(part)
    end
    local rates={}
    local function bar(item,g)
        if item.observe then observe(item) end
        local amount=type(g.value)=="function" and invoke(g.value) or rates[g.type]
        local fraction=math.max(0,math.min(1,tonumber(amount) or 0))
        if fraction==0 or item.rect.a<=0 then return end
        local part=copy(item)
        part.image,part.path=imageCell(g),imagePath(sources[g.src])
        if not part.image or not part.path then return end
        if g.angle==0 then
            part.w=part.w*fraction
            part.image.w=part.image.w*fraction
        else
            part.h=part.h*fraction
            local height=math.floor(part.image.h*fraction)
            part.image.y=part.image.y+part.image.h-height
            part.image.h=height
        end
        paint(part)
    end
    local function prepare(d)
        local item=layout(d,d.id,not d.dst)
        if texts[d.id] then
            item.ref=texts[d.id].ref
            item.label=label(item)
        end
        return item
    end

    local function judgeLayout(d,isNumber)
        if d==false then return nil end
        assert(type(d)=="table" and d.id~=nil,"missing destination id")
        assert(type(d.dst)=="table","missing destination frames")
        local item=prepare(d)
        assert(type(item.center)=="number","invalid offsetcenter")
        local value=isNumber and values[item.key]
        if value then
            assert(math.type(value.digit)=="integer" and value.digit>=1 and value.digit<=64,
                   "invalid digit count")
            for _,key in ipairs({"space","padding","zeropadding"}) do
                assert(type(value[key] or 0)=="number","invalid digit "..key)
            end
            item.comboValue=copy(value)
        end
        return item
    end
    local function judgeSlots(group,field)
        local slots={}
        local context=entry..": judge "..tostring(group.id).."."..field
        local source=group[field]
        if source==nil then return slots end
        assert(type(source)=="table",context..": expected a table")
        for n,d in pairs(source) do
            local ok,item=pcall(judgeLayout,d,field=="numbers")
            if not ok then error(context.."["..tostring(n).."]: "..tostring(item)) end
            slots[n]=item
        end
        return slots
    end
    for i,group in ipairs(skin.judge or {}) do
        assert(type(group)=="table" and group.id~=nil,entry..": missing judge id at "..i)
        judges[group.id]={id=group.id,shift=group.shift,images=judgeSlots(group,"images"),
                          numbers=judgeSlots(group,"numbers")}
    end

    for _,d in ipairs(skin.destination) do
        local item=prepare(d)
        item.rows=notes and d.id==notes.id
        item.group=judges[item.key]~=nil
        if deciding and d.id=="bg" then assert(item.path,"missing Decide background") end
        items[#items+1]=item
    end
    if deciding then assert(#items>0,"empty Decide composition") end

    -- Expose source cells separately from the ordered note draw command.
    local lanesByIndex={}
    if notes then
        for i,rect in ipairs(notes.dst) do
            lanesByIndex[i]=layout({dst={rect}},"@lane:lane"..i)
        end
    end
    local function lanes()
        for i,lane in ipairs(lanesByIndex) do
            if visible(lane) then
                paint(lane)
                for _,kind in ipairs({"note","mine","lnstart","lnend","lnbody","lnactive","lnbodyActive","hcnstart","hcnend","hcnbody","hcnactive","hcndamage","hcnreactive","hcnbodyActive","hcnbodyReactive","hcnbodyMiss","processed"}) do
                    local id=notes[kind] and notes[kind][i]
                    local img,source=imageCell(images[id])
                    if img then
                        if not imagePath(sources[source]) then report("Missing lane sheet "..tostring(id)) end
                        local part=copy(lane)
                        part.id,part.path,part.image="@lane:"..kind..i,imagePath(sources[source]),img
                        part.h=notes.size and notes.size[i] or 18
                        paint(part)
                    elseif id then report("Missing lane sprite "..tostring(id)) end
                end
            end
        end
    end

    local nextPulse,pulse=0,0
    local function gauge(item,f)
        local ms=clock//1000
        if ms>nextPulse then
            pulse=math.floor((randomDecoration or math.random)()*((skin.gauge.range or 3)+1))
            nextPulse=ms+(skin.gauge.cycle or 33)
        end
        local nodes=skin.gauge.nodes
        local count=skin.gauge.parts or 50
        if math.type(count)~="integer" or count<1 or count>1000 then return end
        local lit=f.level>0 and math.max(1,math.floor(f.level*count/100)) or 0
        for i=1,count do
            local high=f.gaugeType>=3 or i*100>=count*(f.gaugeType==0 and 60 or 80)
            local kind=f.gaugeType
            if kind>=6 and #nodes<6*(kind+1) then kind=kind-3 end
            local node=1+6*kind+(high and 0 or 1)+(i==lit and 4 or i<lit-pulse and 0 or 2)
            local part=copy(item)
            part.w=item.w/count
            part.x=item.x+(i-1)*part.w
            part.key,part.observe=nodes[node],nil
            part.image=images[part.key]
            if part.image then widget(part) end
        end
    end
    local function sampleJudge(layoutItem)
        local item=copy(layoutItem)
        item.rect=copy(layoutItem.rect)
        if visible(item) then return item end
    end
    local function feedback(j,f)
        local n=f.grade+1
        if not j.images[n] then return end
        local image=sampleJudge(j.images[n])
        if not image then return end
        if f.observe then f.observe(j.id,"","",0,0,0,0,255,255,255,0,{0,0,-1,-1}) end
        if n<=3 and f.combo>0 and j.numbers[n] then
            local num=sampleJudge(j.numbers[n])
            if num and num.comboValue then
                num.x,num.y=num.x+image.x,num.y+image.y
                local v=copy(num.comboValue)
                v.sample=f.combo
                v.align=2
                num.x=num.x-math.floor(num.w*v.digit/2)
                if j.shift then image.x=image.x-#tostring(f.combo)*(num.w+(v.space or 0))/2 end
                digits(num,v)
            end
        end
        widget(image)
    end
    local initialized=false
    local scratch,previous,angle=0,nil,0
    local function properties(f)
        metadata=f.chart
        panel=f.adjusting and 1 or 0
        flags[160],flags[194],flags[900]=true,true,true
        flags[270]=f.adjusting and f.ready>=0
        flags[80],flags[81]=f.ready<0,f.ready>=0
        local score=result and ex or f.ex
        local maximum=math.max(1,2*f.notes)
        local judged=0
        for i=1,5 do judged=judged+f.counts[i] end
        local current=result and maximum or judged*2
        local rate=score*10000//math.max(1,current)
        rates[110],rates[111]=score/maximum,current>0 and score/current or 0
        rates[112],rates[113]=math.max(0,bestEx)/maximum,math.max(0,bestEx)/maximum
        local target=f.target or f.rankScore or maximum
        local pace=target*math.min(current,maximum)//maximum
        rates[114],rates[115]=pace/maximum,target/maximum
        if f.target or f.rankScore then
            local percent=target*10000//maximum
            refs[122],refs[123],refs[157],refs[158]=percent//100,percent%100,percent//100,percent%100
        end
        rates[102]=f.ready>=0 and 1 or 0
        refs[71],refs[426]=score,f.counts[5]+f.counts[6]
        local total=math.max(1,f.notes)
        refs[100]=(f.counts[1]*150000+f.counts[2]*100000+f.counts[3]*20000)//total
                  +50000*f.maxCombo//total
        if playing or f.effectiveSpeed>0 then refs[310],refs[311]=f.effectiveSpeed//100,f.effectiveSpeed%100 end
        for i=0,4 do flags[180+i]=metadata and metadata.rank==i or false end
        if result then for i=1,7 do indices[449+i]=f.layout[i] end end

        indices[40]=f.gaugeType
        local rank=math.max(0,8-score*9//maximum)
        for i=0,8 do flags[300+i]=rank==i end
        for i=0,7 do flags[200+i]=current>0 and math.max(0,math.min(7,8-score*9//math.max(1,current)))==i end
        for i=0,5 do flags[150+i]=(metadata and metadata.chartDifficulty or 0)==i end
        for _,id in ipairs({90,91,92,368,1163,1164}) do refs[id]=metadata and metadata[id] end
        refs[96],refs[160]=metadata and metadata.level or 0,f.bpm
        refs[101],refs[104],refs[105]=score,f.combo,f.maxCombo
        refs[102],refs[103]=rate//100,rate%100
        refs[115],refs[116]=refs[102],refs[103]
        refs[121],refs[151],refs[153]=target,target,score-pace
        refs[150],refs[152]=math.max(0,bestEx),score-math.max(0,bestEx)
        refs[14],refs[314]=f.coverAmount,f.liftAmount
        if f.adjusting and not f.sudden and not f.lifted then refs[14]=f.storedCover end
        refs[316]=f.coverAmount*(1000-f.liftAmount)//1000
        refs[163],refs[164]=f.remaining//60,f.remaining%60
        for i=1,6 do
            local id=i==6 and 421 or 408+i*2
            refs[id],refs[id+1]=f.fastCounts[i],f.counts[i]-f.fastCounts[i]
        end
        for i=1,5 do refs[79+i],refs[109+i]=f.counts[i],f.counts[i] end
        refs[420],refs[423],refs[424]=f.counts[6],f.early,f.late
        refs[425]=f.counts[4]+f.counts[5]
        if result then
            for i,n in pairs({[372]=f.meanDuration,[374]=f.meanTiming,[376]=f.deviation}) do
                refs[i],refs[i+1]=math.tointeger(math.modf(n/100)),math.abs(n)%100
            end
            flags[293]=true
            refs[171]=score
            refs[176]=not f.unsaved and bestBp or -1
            refs[170]=not f.unsaved and math.max(0,bestEx) or -1
            local prior=math.min(7,math.max(0,8-math.max(0,bestEx)*9//maximum))
            for i=0,7 do flags[320+i]=not f.unsaved and prior==i end
            refs.unsaved=f.unsaved
            refs[172]=not f.unsaved and score-math.max(0,bestEx) or nil
            refs[173]=not f.unsaved and bestCombo or -1
            refs[174]=f.maxCombo
            refs[175]=not f.unsaved and bestCombo>=0 and f.maxCombo-bestCombo or nil
            flags[331]=not f.unsaved and f.maxCombo>math.max(0,bestCombo)
            refs[178]=not f.unsaved and bestBp>=0 and bp-bestBp or nil
            refs[370],refs[371]=f.lampNow,f.unsaved and 0 or f.lampBefore
            indices[370],indices[371]=refs[370],refs[371]
            flags[330]=not f.unsaved and score>math.max(0,bestEx)
            flags[332]=not f.unsaved and (bestBp<0 or bp<bestBp)
            flags[335]=flags[330] and score*9//maximum>math.max(0,bestEx)*9//maximum
        else
            flags[1242],flags[1243]=f.grade>0 and f.fast,f.grade>0 and not f.fast
            timers[140]=f.playing and f.rhythm or nil
            timers[143]=f.ended>=0 and f.ended or nil
            timers[44]=f.maximum>0 and f.maximum-1 or nil
            timers[48]=f.fullCombo>0 and f.fullCombo-1 or nil
            timers[46]=f.judgment>=0 and f.judgment or nil
            for i=1,8 do
                local k=i%8
                timers[70+k]=f.holds[i]>0 and f.holds[i]-1 or nil
                timers[50+k]=f.bombs[i]>0 and f.bombs[i]-1 or nil
                timers[100+k]=f.presses[i]>f.releases[i] and f.presses[i]-1 or nil
                timers[120+k]=f.releases[i]>f.presses[i] and f.releases[i]-1 or nil
            end
        end
    end
    return function(f)
        settings(f)
        f.lift,f.cover=f.liftAmount/1000,f.coverAmount/1000
        if playing then
            flags[32], flags[33] = not f.autoplay, f.autoplay
            flags[82],flags[84]=not f.playback and not f.autoplay,f.playback
        end
        flags[90],flags[91]=f.clear,not f.clear
        refs[74],refs[75]=f.notes,f.maxCombo
        if playing or result then
            properties(f)
            refs[107]=math.floor(f.level)
            refs[407]=f.level>0 and f.level<0.1 and 1 or math.floor(f.level*10)%10
        end
        local input=(header.input or skin.input or 0)*1000
        if deciding then
            timers[1]=f.inputStart>=0 and f.inputStart or nil
            metadata=f.chart
            local difficulty=metadata and metadata.chartDifficulty or 0
            for i=0,5 do
                flags[150+i]=difficulty==i
                refs[44+i]=metadata and difficulty==i and metadata.level or 0
            end
            flags[191]=metadata and metadata.stage or false
            flags[190]=not flags[191]
            hits={}
        else timers[1]=clock>input and input or nil end
        timers[2]=not f.failed and f.fade>=0 and f.fade or nil
        timers[3]=f.failed and f.fade>=0 and f.fade or nil
        timers[40]=f.ready>=0 and f.ready or nil
        timers[41]=f.playing and f.play or nil
        if result then
            timers[150],timers[151]=0,0
            if (skin.ranktime or 0)==0 then timers[152]=0 end
        end
        shifts[1]=offset(nil)
        local now=clock//1000
        if now~=previous then angle=math.modf(scratch/6) end
        shifts[1].r=angle
        if previous then
            local dt=now-previous
            scratch=math.fmod(scratch+2160-dt+(f.scratch and 2160-2*dt or 0),2160)
        end
        previous=now
        shifts[3],shifts[4]=offset(nil),offset(nil)
        shifts[3].y,shifts[4].y=laneHeight*f.lift,-laneHeight*(1-f.lift)*f.cover
        if playing and not initialized and f.ready<0 then shifts[4].y=0 end
        tick()

        for _, item in ipairs(items) do
            item.observe=f.observe
            if visible(item,true) and (item.key~=-100 or flags[191]) then
                local text=""
                if item.ref and metadata then
                    if item.ref==10 then text=metadata.title
                    elseif item.ref==11 then text=metadata.subtitle
                    elseif item.ref==12 then
                        text=metadata.title..(metadata.subtitle~="" and " "..metadata.subtitle or "")
                    elseif item.ref==1003 then text=metadata.tableLabel
                    elseif item.ref>=13 and item.ref<=16 then text=selectionText(item.ref) end
                end
                if (item.ref==1 and not deciding) or item.ref==3 then text=opponent or targetName(0) end
                if playing and texts[item.key] and type(texts[item.key].value)=="function" then
                    text=invoke(texts[item.key].value) or ""
                end
                if sliders[item.key] or lifts[item.key] then
                    slider(item,sliders[item.key] or lifts[item.key],f)
                elseif bars[item.key] then bar(item,bars[item.key])
                elseif item.rows or judges[item.key] or graphs[item.key] or distributions[item.key] or timings[item.key] or
                    (playing and skin.gauge and item.key==skin.gauge.id) then
                    if item.observe and not judges[item.key] then observe(item) end
                    if item.rows then
                        local command=copy(item)
                        command.id="@notes"
                        paint(command)
                    elseif judges[item.key] then feedback(judges[item.key],f)
                    elseif timings[item.key] then
                        local part=copy(item)
                        part.id="@timing"
                        paint(part,timings[item.key].graphColor or "00ff00")
                    elseif distributions[item.key] then
                        local g=distributions[item.key]
                        local part=copy(item)
                        part.id="@distribution"
                        part.graph,part.range,part.position=g.type or 0,g.delay or 500,g.orderReverse or 0
                        paint(part)
                    elseif graphs[item.key] then
                        local graph=graphs[item.key]
                        local part=copy(item)
                        part.id="@gaugegraph"
                        paint(part,table.concat(graph.color or {},","))
                    else gauge(item,f) end
                elseif item.key=="hidden-cover" then
                    if item.observe then
                        -- A fresh stage has no hidden offset until lane evaluation.
                        -- A retry inherits the disabled cover from the previous play.
                        if initialized or f.restarted or f.ready>=0 then item.rect.a=0 end
                        observe(item,"",{0,0,-1,-1})
                    end
                elseif not texts[item.key] or text~="" then
                    -- A graph destination without a matching source has no drawable.
                    if not (playing and skin.graph) or item.image or selectors[item.key] or
                       values[item.key] or texts[item.key] or tonumber(item.key) or
                       (skin.bga and item.key==skin.bga.id) then widget(item,text) end
                end
            end
        end
        if notes then lanes() end
        initialized=true
        local function ms(key)
            local n = header[key] or skin[key] or 0
            assert(math.type(n) == "integer" and n >= 0 and n <= 2147483647, "invalid skin time "..key)
            return n * 1000
        end
        return skin.w,skin.h,entry,nil,nil,nil,nil,nil,ms("input"),ms("scene"),ms("fadeout"),
               ms("loadstart")+ms("loadend"),ms("playstart"),ms("close"),ms("finishmargin")
    end
end


assert(skin.type == 5 and skin.w > 0 and skin.h > 0, "invalid selection canvas")
local list = assert(skin.songlist, "missing song list")
local center = assert(math.tointeger(list.center), "invalid song list center") + 1
assert(list.liston[center] and list.listoff[center], "missing center row")

local graphs={}
for _,g in ipairs(skin.judgegraph or {}) do
    if g.type==0 then graphs[g.id]=1 end
end
for _,g in ipairs(skin.bpmgraph or {}) do graphs[g.id]=2 end
for id,slider in pairs(sliders) do
    if slider.type==1 then images[id]=slider end
end
local elements = {}
local has_title,has_list = false,false
for _, d in ipairs(skin.destination) do
    local ref = texts[d.id] and texts[d.id].ref
    local title = ref == 10 or ref == 12
    if list.id and d.id==list.id then
        has_list=true
        local ok,item=pcall(layout,d,d.id,true)
        if ok then
            item.rows=true
            elements[#elements+1]=item
        else report(tostring(item)) end
    elseif d.dst and (graphs[d.id] or d.id==-100 or texts[d.id] or images[d.id] or selectors[d.id] or values[d.id] or d.draw or d.op) then
        local ok, item = pcall(layout, d, d.id)
        if ok then
            item.title = title
            item.ref = ref
            item.hover = d.mouseRect
            item.localSelector = (images[d.id] and images[d.id].act==79) or
                item.id:match("^rival_name_panel_rect") or
                item.id=="default_rivaldata_rivalname" or item.id=="default_rivaldata_rivalselect"
            item.fit = d.stretch==1
            item.graph = graphs[d.id]
            has_title = has_title or title
            elements[#elements+1] = item
        else
            io.stderr:write(tostring(item), "\n")
        end
    end
end
assert(has_title, "missing title destination")

for _, item in ipairs(elements) do
    if item.ref then item.label = label(item) end
end

local function rowLabel(index)
    local entries = list.text or {}
    for _, i in ipairs({index, 1}) do
        local d = entries[i]
        if d and texts[d.id] then
            local ok, item = pcall(layout, d, d.id)
            if ok then return label(item) end
        end
    end
end
local labels = {rowLabel(3),rowLabel(5),rowLabel(7),rowLabel(8),[5]=rowLabel(9),[6]=rowLabel(10)}

local rows = {}
for i, row in ipairs(list.listoff) do
    local d = i == center and list.liston[i] or row
    local ok, pair = pcall(function()
        local set = sets[d.id] or {}
        local pair={}
        for _,kind in ipairs{1,2,3,4,5,6} do
            local fallback=(kind==3 and set[2]) or set[1]
            pair[kind]=layout(d,set[kind] or fallback or d.id or "row")
        end
        return pair
    end)
    if ok then rows[i] = pair
    elseif i == center then error(pair)
    else
        io.stderr:write(tostring(pair), "\n")
        rows[i] = false
    end
end
assert(rows[center], "sparse song list")

local levels={}
for i,d in ipairs(list.level or {}) do
    local ok,item=pcall(layout,d,d.id)
    if ok and values[d.id] then levels[i]=item end
end
local bars,lamps={},{}
for i,d in ipairs(list.lamp or {}) do
    local ok,item=pcall(layout,d,d.id)
    if ok then lamps[i]=item end
end
local direct={}
for _,id in ipairs{14,19,316,317,318,40,42,55,59,72,74,75,77,78,79,301,302,303,304,305,306,307,330,331,341} do direct[id]=true end

local graph=list.graph
local source=graph and index(skin.graph)[graph.id]
local lampGraph=source and source.type==-1 and layout(graph,graph.id)
local function drawDistribution(item,stats)
    if not stats or stats.count==0 or not lampGraph or not visible(lampGraph) then return end
    local x,y=grid(source)
    if not x or x*y%11~=0 then return end
    local frame=cycleIndex(source,x*y//11)
    local offset=0
    for lamp=10,0,-1 do
        local count=stats.lamps[lamp]
        if count then
            local part=copy(lampGraph)
            part.x=item.x+part.x+part.w*offset/stats.count
            part.y=item.y+part.y
            part.w=part.w*count/stats.count
            part.image=cell(source,x,y,frame*11+lamp)
            part.path=imagePath(sources[source.src])
            paint(part)
            offset=offset+count
        end
    end
end
local hold=list.label and list.label[1]
local badge=hold and layout(hold,hold.id)
local freshLabel=rowLabel(4)
local function paintRows(display,f)
    local lights,numbers,badges={},{},{}
    for i, row in ipairs(rows) do
        local n = (current - 1 + i - center) % #songs + 1
        local indexed=songs.ordinals and f.catalog[songs.ordinals[n]]
        local kind=1
        if folder(n) then kind=container(f,n) and 6 or snapshot=="" and 2 or 3
        elseif live and songs.charts[n].course then
            kind=songs.charts[n].missing and 5 or 4
        elseif indexed and indexed.missing then kind=5
        elseif live and (not songs.charts[n].path or (n==current and f.missing)) then kind=5 end
        local neighbor=live and kind==1 and n~=current and songs.charts[n]
        local summary=neighbor and f.bars[neighbor.path]
        if summary and summary.digest~=neighbor.digest then summary=nil end
        if summary and not summary.available then kind=5 end
        local item = row and row[kind]
        local style = indexed and indexed.fresh and freshLabel or labels[kind]
        if item and visible(item) then
            bars[i-1]=item
            paint(item, n == current and display or songs[n], i == center, style)
            if kind==3 then drawDistribution(item,distribution(f,n)) end
            if neighbor and neighbor.digest then
                local chart=neighbor
                if not f.seen[chart.path] and #f.requests<128 then
                    f.seen[chart.path]=true
                    table.insert(f.requests,chart.path)
                    table.insert(f.requests,chart.digest)
                end
            end
            local lampIndex=kind==1 and (n==current and f.lamp or indexed and indexed.lamp or summary and summary.lamp) or 0
            local lamp=lamps[lampIndex+1]
            if lamp and visible(lamp) then
                local part=copy(lamp)
                part.x,part.y=item.x+lamp.x,item.y+lamp.y
                lights[#lights+1]=part
            end
            local data=kind==1 and (n==current and f.chart or indexed or summary)
            if data and data.holds and badge and visible(badge) then
                local part=copy(badge)
                part.x,part.y=item.x+badge.x,item.y+badge.y
                badges[#badges+1]=part
            end
            local level=data and data.level>=0 and (levels[data.difficulty+1] or levels[1])
            if level and visible(level) then
                local part,value=copy(level),copy(values[level.key])
                part.x,part.y=item.x+level.x,item.y+level.y
                value.sample=data.level
                numbers[#numbers+1]={part,value}
            end
        end
    end
    -- Lamp sprites overlap adjacent bars. Draw them above every background.
    for _,light in ipairs(lights) do widget(light) end
    for _,pair in ipairs(numbers) do digits(pair[1],pair[2]) end
    for _,part in ipairs(badges) do widget(part) end
end

return function(f,step,action,x,y,direction)
    if action=="resume" then
        timers,panel={[11]=0},0
        for _,event in pairs(events) do event.last=nil end
    end
    settings(f)
    local now,activePanel=clock,f.panel
    pending=nil
    if action=="click" then
        local handled=false
        for i=#hits,1,-1 do
            local item,target=hits[i].item,hits[i].target
            if x>=item.x and x<=item.x+item.w and y>=item.y and y<=item.y+item.h then
                handled=true
                local click=target.click or 0
                if click==1 then direction=-direction
                elseif click==2 then direction=x>=item.x+item.w/2 and 1 or -1
                elseif click==3 then direction=y>=item.y+item.h/2 and 1 or -1 end
                -- Only a direct click binding can change stored client options.
                if direct[target.act] then pending=target.act*direction
                else invoke(dispatch,target.act,direction) end
                break
            end
        end
        if not handled and panel==0 then
            for _,index in ipairs(list.clickable or {}) do
                local item=bars[index]
                if item and x>=item.x and x<=item.x+item.w and y>=item.y and y<=item.y+item.h then
                    if direction>0 then
                        step,pending=index+1-center,1
                    else pending=2 end
                    break
                end
            end
        end
    end
    hits,bars={},{}
    f.requests,f.seen={},{}
    if panel ~= activePanel then
        if panel>0 then timers[20+panel],timers[30+panel]=nil,now end
        if activePanel>0 then timers[20+activePanel],timers[30+activePanel]=now,nil end
        panel=activePanel
    end
    local previous, index = songs,current
    local selected, prefix = nil, ""
    if snapshot ~= "" and action == "open" and folder(current) then
        descend()
    elseif live and action == "open" then
        local chart = songs.charts[current]
        if chart.course then
            selected = chart
        elseif chart.path and regular(chart.path) then
            selected = chart
        elseif chart.path then
            prefix = "[Missing] "
        end
    elseif action == "back" and #parents > 0 then
        songs, current = table.unpack(table.remove(parents))
    end
    current = (current - 1 + step) % #songs + 1
    local row = live and not folder(current) and songs.charts[current] or nil
    local path = row and row.path
    local available=path and regular(path) and path
    f.missing=row and not available and (not row.course or row.missing)
    local changed=previous~=songs or index~=current
    if changed or (row and not available) then
        if changed then timers[11]=now end
        f.lamp,f.best,f.minimum,f.plays,f.clears=0,-1,-1,0,0
        f.recordCombo,f.early,f.late=-1,-1,-1
        f.chart=nil
        settings(f)
    end
    if folder(current) then
        local stats=distribution(f,current)
        refs[300]=stats and stats.count or 0
    end
    tick()
    if row and not row.path and f.missing then prefix="[Missing] " end
    local display = songs[current]
    -- Legacy definitions omit the list destination. Insert their rows
    -- beneath the active panel without reordering any declared layers.
    local function hovered(item)
        local rect=item.hover
        if not rect then return true end
        if not f.mouseX or type(rect)~="table" then return false end
        local x,y=f.mouseX-item.x-(rect.x or 0),f.mouseY-item.y-(rect.y or 0)
        return x>=0 and x<(rect.w or 0) and y>=0 and y<(rect.h or 0)
    end
    if live and not folder(current) and not f.chart and songs.loaded then
        songs.loaded[current]=nil
    end
    if not folder(current) and f.chart and elapsed(11,1000)>350 then
        songs.loaded=songs.loaded or {}
        songs.loaded[current]=true
    end
    local implicit=not has_list
    for _, item in ipairs(elements) do
        -- SkinNumber prepares the value before its own draw predicate.
        -- Earlier destinations still see the preceding frame's callback state.
        local v=values[item.key]
        if v and type(v.value)=="function" then v.sample=invoke(v.value) end
        item.observe=f.observe
        if visible(item,true) and hovered(item) then
            local slider=sliders[item.key]
            if slider and slider.type==1 and slider.angle==2 then
                item.range,item.position=slider.range,(current-1)/#songs
            end
            if implicit and panel>0 and item.timer==panel+20 then
                paintRows(display,f)
                implicit=false
            end
            if item.rows then
                if item.observe then observe(item) end
                if item.rect.a>0 then paintRows(display,f) end
            elseif item.graph then
                if item.observe then observe(item) end
                if item.rect.a>0 and f.chart and songs.loaded and songs.loaded[current] then paint(item)
                elseif item.rect.a>0 and item.graph==1 then
                    local empty=copy(item)
                    empty.graph=3
                    paint(empty)
                end
            elseif item.key==-100 then
                if flags[191] then widget(item) end
            else
                local value=item.title and display or selectionText(item.ref)
                if item.localSelector and not item.ref and texts[item.key] and type(texts[item.key].constantText)=="string" then
                    value=texts[item.key].constantText
                end
                local unavailable=f.retained and folder(current) and (item.title or item.ref==1000)
                if not unavailable and (not item.ref or item.title or value~="") then widget(item,value)
                elseif item.ref==30 and item.observe then observe(item,value) end
            end
        end
    end
    if implicit then paintRows(display,f) end
    return skin.w, skin.h, prefix .. display, position(),
           selected and selected.path, selected and selected.digest,
           available, row and row.digest,nil,nil,nil,nil,nil,nil,nil,folder(current),pending,f.requests,songs.ordinals and songs.ordinals[current],#parents,selected and selected.course
end
