-- Host privileges stay in this chunk. Skin chunks share a separate environment.
local entry, resolve, emit, snapshot, regular, ex, bp, bestEx, bestBp = ...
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
    elseif level == "" or not validDigest(digest) or n < 1 or n > 50000 then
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

local modern
local function position()
    if not modern then return end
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
    local limit = 16 * 1024 * 1024
    local data = assert(file:read(limit + 1), "empty table snapshot")
    assert(#data <= limit and data:sub(-1) == "\n" and utf8.len(data), "invalid table snapshot")
    songs = {}
    local count = 0
    for line in data:gmatch("([^\n]*)\n") do
        count = count + 1
        local name, level, title, digest, path =
            line:match("^([^%c]+)\t([^%c]+)\t([^%c]+)\t([^%c]+)\t([^%c]+)$")
        if not digest then
            name, level, title = line:match("^([^%c]+)\t([^%c]+)\t([^%c]+)$")
        end
        if count == 1 then modern = digest ~= nil end
        assert(count <= 50000 and name and #name <= 512 and #level <= 512 and #title <= 512
               and modern == (digest ~= nil), "invalid table row " .. count)
        local tracks = append(append(songs, name), level)
        if modern then
            assert(validDigest(digest) and #title <= 502, "invalid chart row " .. count)
            tracks.charts = tracks.charts or {}
            tracks.counts = tracks.counts or {}
            local n = (tracks.counts[digest] or 0) + 1
            tracks.counts[digest] = n
            tracks.charts[#tracks + 1] = {digest=digest, occurrence=n, path=decodePath(path)}
            if path == "-" then title = "[Missing] " .. title end
        end
        tracks[#tracks + 1] = title
    end
    if modern then restore() end
end

local function folder(n)
    if snapshot == "" then return n == 3 end
    return #parents < 2
end

local chosen = {}
local panel = 0
local function option(id)
    if id >= 21 and id <= 23 then return id == panel + 20 end
    if chosen[id] then return true end
    return (id == 1 and folder(current)) or (id == 2 and not folder(current))
end

local function unsupported(name, source)
    return function()
        local message = (source or "") .. "unsupported call " .. name
        io.stderr:write(debug.traceback(message, 2), "\n")
        error(message, 2)
    end
end

local function api(name, fields)
    return setmetatable(fields or {}, {__index = function(_, key)
        io.stderr:write(debug.getinfo(2, "S").source, ": unsupported call or field ",
                        name, ".", tostring(key), "\n")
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
local refs, clock, opened = {}, 0, 0
if entry == "result.luaskin" then
    refs = {[101]=ex, [177]=bp, [170]=bestEx, [176]=bestBp}
end
local function run(config)
    local state = api("main_state", {
        option = option,
        offset = function() return {x=0,y=0,w=0,h=0,a=0} end,
        select_pressed = function() return panel == 2 or panel == 3 end,
        text = function(id) return (id == 10 or id == 12) and songs[current] or "" end,
        number = function(id) return refs[id] or 0 end,
        timer_off_value = math.mininteger,
        timer = function(id)
            if id == 11 then return 0 end
            if panel > 0 and id == 20+panel then return opened end
            return math.mininteger
        end,
        time = function() return clock end
    })

    local env = {
        skin_config = config, coroutine = api("coroutine"),
        xpcall = function(fn, handler, ...)
            return xpcall(fn, function(message)
                io.stderr:write(tostring(message), "\n")
                return handler(message)
            end, ...)
        end,
        assert = assert, error = error, ipairs = ipairs, pairs = pairs, next = next,
        pcall = function(...)
            local result = table.pack(pcall(...))
            if not result[1] then io.stderr:write(tostring(result[2]), "\n") end
            return table.unpack(result, 1, result.n)
        end, select = select, tonumber = tonumber, tostring = tostring,
        type = type, math = copy(math), string = copy(string), table = copy(table), utf8 = copy(utf8),
        io = api("io", {open = open}), os = api("os"), luajava = api("luajava"),
        debug = api("debug"), package = api("package"),
        load = unsupported("load"), loadfile = unsupported("loadfile"),
        loadstring = unsupported("loadstring"), unpack = table.unpack
    }
    for _, name in ipairs({"print", "setmetatable", "getmetatable", "rawget", "rawset",
                           "collectgarbage", "warn", "rawlen", "rawequal", "getfenv", "setfenv"}) do
        env[name] = unsupported(name)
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

local header = run()
local choices = {}
for _, property in ipairs(header.property or {}) do
    if property.item and property.item[1] then choices[property.name] = property.item[1].op end
end
for _, id in pairs(choices) do chosen[id] = true end
local offsets = {}
for _, item in ipairs(header.offset or {}) do
    offsets[item.name] = {x=0, y=0, w=0, h=0, r=0, g=0, b=0, a=0}
end
local config = api("skin_config", {option = choices, offset = offsets, file_path = {}, get_path = function(path) return path end})
local skin = run(config)
local function index(entries, field)
    local result = {}
    for _, item in ipairs(entries or {}) do result[item.id] = field and item[field] or item end
    return result
end
local sources = index(skin.source, "path")
local images = index(skin.image)
local sets = index(skin.imageset, "images")
local selectors = index(skin.imageset)
local values = index(skin.value)
local fonts = index(skin.font, "path")
local texts = index(skin.text)

local function layout(destination, id)
    local rect = {}
    for _, frame in ipairs(destination.dst) do
        for key, value in pairs(frame) do rect[key] = value end
    end
    assert(rect.x and rect.y and rect.w and rect.h, "incomplete destination " .. tostring(id))
    local image = images[id]
    local path = image and sources[image.src]
    return {key = id, id = tostring(id), x = rect.x, y = rect.y, w = rect.w, h = rect.h,
            path = path and resolve(path, true), image = image, op = destination.op,
            draw = destination.draw, timer = destination.timer, alpha = rect.a, rect = rect}
end

-- The single-song renderer consumes fixed geometry and static art.
if entry == "play7ac.luaskin" or entry == "result.luaskin" then
    local items, seen = {}, {}
    local wanted = {background=true, bga=true, songinfobar=true, songinfobar_center=true,
                    bg_default_failed=true, bg_default_clear=true, topShadow=true, bottomShadow=true}
    local result = entry == "result.luaskin"
    if result then wanted.mainFrame, wanted.whiteBar = true, true end
    local function scoreDigits(d, value, score)
        -- Right-aligned unsigned values in the installed result skin.
        if score < 0 or seen[value.ref] or d.op or d.draw or d.timer then return end
        local digits = tostring(score)
        if value.divx ~= 11 or (value.divy or 1) ~= 1 or value.cycle
            or (value.align or 0) ~= 0 or (value.zeropadding or 0) ~= 0
            or math.type(value.digit) ~= "integer" or value.digit > 19
            or #digits > value.digit then return end
        local source = sources[value.src]
        local path = source and resolve(source, true)
        if not path then
            io.stderr:write("Missing result digit sheet for field ", value.ref, "\n")
            return
        end
        seen[value.ref] = true
        local cell = value.w / value.divx
        for i=1,#digits do
            local part = layout(d, d.id)
            part.id = "score:" .. value.ref .. ":" .. i
            part.x = part.x + (value.digit - #digits + i - 1) * part.w
            part.path = path
            part.image = {x=value.x + tonumber(digits:sub(i,i))*cell,
                          y=value.y,w=cell,h=value.h}
            items[#items+1] = part
        end
    end
    for _, d in ipairs(skin.destination) do
        local value = result and values[d.id]
        if value and refs[value.ref] then scoreDigits(d, value, refs[value.ref]) end
        if wanted[d.id] and not seen[d.id] then
            items[#items+1] = layout(d, d.id)
            seen[d.id] = true
        end
    end
    if skin.note then
        for i, rect in ipairs(skin.note.dst) do
            items[#items+1] = layout({dst={rect}}, "lane"..i)
        end
    end
    return function()
        for _, item in ipairs(items) do
            local src = item.image or {}
            emit(item.id,item.x,item.y,item.w,item.h,"",item.path or "",
                 src.x or 0,src.y or 0,src.w or -1,src.h or -1,false,0,"",0,0,
                 0,0,0,0,255,255,255,255,false)
        end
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

local function visible(item)
    if item.alpha == 0 then return false end
    if item.timer ~= nil and item.timer ~= 0 and item.timer ~= 11 and (panel == 0 or item.timer ~= 20 + panel) then return false end
    if item.op and type(item.op) ~= "table" then return false end
    for _, id in ipairs(item.op or {}) do
        if type(id) ~= "number" then return false end
        if option(math.abs(id)) ~= (id > 0) then return false end
    end
    if not item.draw then return true end
    local ok, show = pcall(item.draw)
    if not ok then io.stderr:write(tostring(show), "\n") end
    return ok and show
end

local elements = {}
local has_title = false
for _, d in ipairs(skin.destination) do
    local ref = texts[d.id] and texts[d.id].ref
    local title = ref == 10 or ref == 12
    if d.dst and (title or images[d.id] or d.draw or d.op) then
        local ok, item = pcall(layout, d, d.id)
        if ok then
            item.title = title
            has_title = has_title or title
            elements[#elements+1] = item
        else
            io.stderr:write(tostring(item), "\n")
        end
    end
end
assert(has_title, "missing title destination")

local function firstCell(size, divisions)
    if not size or size < 0 then return -1 end
    return size / math.max(1, divisions or 1)
end

local function field(item, source, key, default)
    local value = source[key]
    if value == nil then return default end
    local number = tonumber(value)
    if number and math.abs(number) <= 1000000 then return number end
    io.stderr:write("Invalid text ", key, " for ", item.id, "\n")
    return default
end

local function label(item)
    local definition = texts[item.key] or {}
    local path = fonts[definition.font]
    return {font = path and resolve(path) or "", size = field(item, definition, "size", 0),
            align = field(item, definition, "align", 0),
            overflow = field(item, definition, "overflow", 0),
            rect = item.rect}
end
for _, item in ipairs(elements) do
    if item.title then item.label = label(item) end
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
local songLabel, folderLabel = rowLabel(3), rowLabel(5)

local function paint(item, text, selected, relative)
    local style = relative or item.label or {}
    local box = style.rect or (text and item.rect) or item
    local x = box.x + (relative and item.x or 0)
    local y = box.y + (relative and item.y or 0)
    local src = item.image or {}
    emit(item.id, item.x, item.y, item.w, item.h, text or "", item.path or "",
         src.x or 0, src.y or 0, firstCell(src.w, src.divx), firstCell(src.h, src.divy),
         selected or false, style.align or 0, style.font or "", style.size or 0,
         style.overflow or 0, x, y, box.w, box.h, field(item, box, "r", 255),
         field(item, box, "g", 255), field(item, box, "b", 255),
         field(item, box, "a", 255), item.title or false)
end

local rows = {}
for i, row in ipairs(list.listoff) do
    local d = i == center and list.liston[i] or row
    local ok, pair = pcall(function()
        local set = sets[d.id] or {}
        return {layout(d, set[1] or d.id or "row"), layout(d, set[2] or d.id or "row")}
    end)
    if ok then rows[i] = pair
    elseif i == center then error(pair)
    else
        io.stderr:write(tostring(pair), "\n")
        rows[i] = false
    end
end
assert(rows[center], "sparse song list")

return function(step, action, activePanel, mode, duration, sudden, lifted, bga, gauge, shift, fix, now, assist, offset, autoTiming, autoBga)
    clock = now
    if panel ~= activePanel then opened = now end
    panel = activePanel
    refs = {[43]=0,[54]=0,[42]=mode,[40]=gauge,[55]=fix,[78]=shift,[330]=sudden and 1 or 0,[331]=lifted and 1 or 0,
            [72]=autoBga and 1 or bga and 0 or 2,[74]=offset,[75]=autoTiming and 1 or 0,[312]=duration,[313]=math.floor(duration*3/5)}
    for i=1,7 do refs[300+i]=(assist >> (i-1)) & 1 end
    local selected, prefix = nil, ""
    if snapshot ~= "" and action == "open" and folder(current) then
        descend()
    elseif modern and action == "open" then
        local chart = songs.charts[current]
        if chart.path and regular(chart.path) then
            selected, prefix = chart, "[Selected] "
        elseif chart.path then
            prefix = "[Missing] "
        end
    elseif action == "back" and #parents > 0 then
        songs, current = table.unpack(table.remove(parents))
    end
    current = (current - 1 + step) % #songs + 1
    local display = prefix .. songs[current]
    for _, item in ipairs(elements) do
        if not (type(item.timer) == "number" and item.timer >= 21 and item.timer <= 23) and visible(item) then paint(item, item.title and display) end
    end
    for i, row in ipairs(rows) do
        local n = (current - 1 + i - center) % #songs + 1
        local item = row and row[folder(n) and 2 or 1]
        local style = songLabel
        if folder(n) then style = folderLabel end
        if item and visible(item) then paint(item, n == current and display or songs[n], i == center, style) end
    end
    if panel > 0 then
        for _, item in ipairs(elements) do
            if item.timer == panel + 20 and visible(item) then
                local set = selectors[item.key]
                local value = values[item.key]
                local img = item.image
                if item.key == -110 then paint(item) end
                if set then img = refs[set.ref] and images[set.images[refs[set.ref]+1]] end
                if value and refs[value.ref] then
                    local digits = tostring(refs[value.ref])
                    for i=1,#digits do
                        local d = tonumber(digits:sub(i,i)) or 11
                        local cell = value.w/value.divx
                        local digit = copy(item)
                        digit.x = item.x + (i-1)*item.w
                        digit.image = {x=value.x + d*cell,y=value.y,w=cell,h=value.h}
                        digit.path = resolve(sources[value.src],true)
                        paint(digit)
                    end
                elseif img and sources[img.src] then
                    local part = copy(item)
                    part.image = copy(img)
                    if refs[img.ref] and img.divy then
                        part.image.y = (img.y or 0) + refs[img.ref]*img.h/img.divy
                    end
                    part.path = resolve(sources[img.src],true)
                    paint(part)
                end
            end
        end
    end
    local row = modern and not folder(current) and songs.charts[current] or nil
    local path = row and row.path
    return skin.w, skin.h, display, position(),
           selected and selected.path, selected and selected.digest,
           path and regular(path) and path, row and row.digest,nil,nil,nil,nil,nil,nil,nil,folder(current)
end
