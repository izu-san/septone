local host = ...
local barMovedUs, bestBp, bestEx = host.barMovedUs, host.bestBp, host.bestEx
local bp, breaks, entry = host.bp, host.breaks, host.entry
local ex, flags, folder = host.ex, host.flags, host.folder
local live, option, parents = host.live, host.option, host.parents
local randomDecoration, resolve, scene = host.randomDecoration, host.resolve, host.scene
local selectionText = host.selectionText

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
local events, active, shifts = {}, {}, {}
host.timers, host.hits = {}, {}
local refs, depth = {}, 0
host.indices, host.clock = {}, 0
local gaugeType, gaugeLevel = 0, 0
local result = scene==7 or scene==15
local playing = scene==0
local deciding = scene==6
if result then refs = {[425]=breaks,[71]=ex,[101]=ex,[177]=bp,[170]=bestEx,[176]=bestBp}
elseif not playing and not deciding then host.timers[11] = barMovedUs end

local function container(f,n)
    if not folder(n) then return false end
    local name=host.songs[n]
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
    local level=host.songs[host.songs[n]]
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
    host.opponent=f.selectedRival or f.opponent
    host.localRivals,host.rankTarget=f.rivalsAvailable,f.rankTarget
    refs[271]=f.target
    if not (playing or result or deciding) then
        local goal=host.rankTarget==29 and f.target or nil
        refs[121],refs[151]=goal,goal
        refs[153]=goal and f.comparison>=0 and f.comparison-goal or nil
    end
    host.clock=f.us
    for slot=0,3 do
        local base=slot==0 and 196 or 1193+3*slot
        local exists=f.slots & (1<<slot) ~= 0
        local saved=f.saved & (1<<slot) ~= 0
        local selectable=result or (not playing and not deciding and not folder(host.current) and
            not (live and host.songs.charts[host.current].course))
        flags[base]=selectable and not exists
        flags[base+1],flags[base+2]=selectable and exists and not saved,result and saved
        flags[1205+slot]=f.selectedSlot==slot
    end
    gaugeType,gaugeLevel=f.gaugeType,f.level
    refs[341]=f.bottom
    flags[41],flags[40]=f.bga,not f.bga
    host.indices = {[42]=f.mode,[40]=f.gauge,[55]=f.fix,[78]=f.shift,[341]=f.bottom,
               [330]=f.sudden and 1 or 0,[331]=f.lifted and 1 or 0,
               [72]=f.autoBga and 1 or f.bga and 0 or 2,[75]=f.autoTiming and 1 or 0}
    if not (playing or result or deciding) then
        if folder(host.current) and not f.retained then host.indices[89],host.indices[90],host.indices[55]=-1,-1,-1 end
        flags[50],flags[51],flags[192]=true,false,true
        flags[624],flags[625]=not host.opponent,host.opponent~=nil
        host.indices[371]=-1
        for id=21,29 do refs[id]=f[id] end
        local indexed=host.songs.ordinals and f.catalog[host.songs.ordinals[host.current]]
        if indexed then
            f.chart=not indexed.missing and indexed
            f.lamp=indexed.lamp
        end
        local score=indexed or f
        -- Direct entry can return to a container while the player resource
        -- still exposes the chart. Indexed rows keep their own metadata.
        local resource=f.retained and folder(host.current) and f.chart
        local data=resource or (not folder(host.current) and f.chart)
        host.metadata=data
        flags[191]=data and data.stage or false
        flags[190]=not flags[191]
        flags[160]=not not data
        for rank=0,4 do flags[180+rank]=data and data.rank==rank or false end
        for _,id in ipairs{74,90,91,1163,1164} do
            refs[id]=data and data[id] or nil
        end
        local analyzed=resource or data and host.songs.loaded and host.songs.loaded[host.current]
        for _,id in ipairs{92,350,351,352,353,360,362,364,368} do
            refs[id]=analyzed and data[id] or nil
        end
        refs[30],refs[31],refs[333]=f.totalPlays,f.totalClears,f.totalNotes
        refs[17]=f.playtime and f.playtime//3600
        refs[18]=f.playtime and f.playtime//60%60
        refs[19]=f.playtime and f.playtime%60
        refs[300]=nil
        refs[77],refs[78],refs[79]=score.plays,score.clears,score.plays-score.clears
        host.indices[370],refs[370]=score.best>=0 and f.lamp or -1,f.lamp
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
    for i=1,7 do host.indices[300+i]=(f.assist >> (i-1)) & 1 end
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
local function timer(id) return host.timers[id] or off end
local function elapsed(id, divisor)
    local start = timer(id)
    if start == off then return -1 end
    local dt = host.clock - start
    return dt < 0 and -((-dt)//divisor) or dt//divisor
end
local function setTimer(id, start)
    assert(math.type(id)=="integer" and id>=10000 and id<=19999,"protected timer")
    assert(math.type(start)=="integer" and (start==off or start>=0),"invalid timer start")
    if not active[id] then host.timers[id]=start end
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
    if event then event.last=host.clock end
    return true
end
local function offset(id)
    return shifts[id] or {x=0,y=0,w=0,h=0,r=0,a=0}
end
local function run(config)
    local state = api("main_state", {
        option = option, offset = function(id) return copy(offset(id)) end,
        select_pressed = function() return host.panel == 2 or host.panel == 3 end,
        start_pressed = function() return host.panel == 1 or host.panel == 3 end,
        text = selectionText,
        number = number, event_index = function(id) return host.indices[id] or 0 end,
        exscore = function() return math.max(0,refs[101] or 0) end,
        gauge = function() return playing and gaugeLevel or 0 end,
        gauge_type = function() return playing and gaugeType or 0 end,
        timer_off_value = off, timer = timer, set_timer = setTimer, event_exec = dispatch,
        timer_is_on = function(id) return timer(id)~=off end,
        timer_is_off = function(id) return timer(id)==off end,
        timer_elapsed = function(id) return elapsed(id,1) end,
        timer_elapsed_ms = function(id) return elapsed(id,1000) end,
        timer_elapsed_seconds = function(id) return timer(id)==off and -1 or elapsed(id,1)/1e6 end,
        time = function() return host.clock end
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
        io = api("io", {open = open}), os = api("os",{clock=function() return host.clock/1000000 end}), luajava = api("luajava"),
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

host.active, host.api, host.container = active, api, container
host.copy, host.deciding, host.dispatch = copy, deciding, dispatch
host.distribution, host.elapsed, host.events = distribution, elapsed, events
host.invoke, host.off, host.offset = invoke, off, offset
host.playing, host.refs, host.report = playing, refs, report
host.result, host.run, host.settings = result, run, settings
host.shifts, host.timer, host.unset = shifts, timer, unset
