local host = ...
local catalogued, depthAtStart, snapshot = host.catalogued, host.depthAtStart, host.snapshot

host.songs = {"First Light \u{671d}", "Afterglow \u{5915}", "Favorites \u{661f}"}
host.current = 1
local parents, titles = {}, {}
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
    parents[#parents + 1] = {host.songs, host.current}
    host.songs, host.current = host.songs[host.songs[host.current]], 1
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
    if not name or not host.songs[name] then return end
    local n = tonumber(occurrence)
    if digest == "" then
        if n ~= 0 then return end
    elseif level == "" or not validDigest(digest) or n < 1 or n > 200000 then
        return
    end
    for i, value in ipairs(host.songs) do
        if value == name then host.current = i; break end
    end
    if level == "" then return end
    descend()
    if not host.songs[level] then return end
    for i, value in ipairs(host.songs) do
        if value == level then host.current = i; break end
    end
    if digest == "" then return end
    descend()
    for i, chart in ipairs(host.songs.charts) do
        if chart.digest == digest and chart.occurrence == n then host.current = i; break end
    end
end

local live = snapshot ~= "" and not catalogued
local function position()
    if not live then return end
    local fields = {"", "", "", "0"}
    for i, parent in ipairs(parents) do fields[i] = parent[1][parent[2]] end
    if #parents < 2 then
        fields[#parents + 1] = host.songs[host.current]
    else
        local chart = host.songs.charts[host.current]
        fields[3], fields[4] = chart.digest, chart.occurrence
    end
    return table.concat(fields, "\t")
end

if snapshot ~= "" then
    local file <close> = assert(io.open(snapshot, "rb"))
    local limit = 64 * 1024 * 1024
    local data = assert(file:read(limit + 1), "empty table snapshot")
    assert(#data <= limit and data:sub(-1) == "\n" and utf8.len(data), "invalid table snapshot")
    host.songs = {}
    local count = 0
    for line in data:gmatch("([^\n]*)\n") do
        count = count + 1
        local name, level, title, digest, path =
            line:match("^([^%c]+)\t([^%c]+)\t([^%c]+)\t([^%c]+)\t([^%c]+)$")
        assert(count <= 200000 and name and #name <= 512 and #level <= 512,
               "invalid table row " .. count)
        local tracks = append(append(host.songs, name), level)
        assert(validDigest(digest) and #title <= 502, "invalid chart row " .. count)
        tracks.charts = tracks.charts or {}
        tracks.counts = tracks.counts or {}
        local n = (tracks.counts[digest] or 0) + 1
        tracks.counts[digest] = n
        local row = {digest=digest, occurrence=n}
        if path:sub(1,7) == "course:" then
            assert(#path > 7 and #path <= 600007, "invalid course row")
            tracks.hasCourse = true
            row.course = path:sub(8)
            row.missing = row.course:find('"-"', 1, true) ~= nil
        else
            if path:sub(1,6) == "table:" then
                row.path = assert(decodePath(path:sub(7)), "missing table path")
            else
                row.path = decodePath(path)
            end
            if not row.path or path:sub(1,6)=="table:" then
                titles[digest] = titles[digest] or title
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
        assert(#parents<2 and host.songs[host.songs[host.current]], "invalid initial folder depth")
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
host.rankTarget=27
local function targetName(offset)
    local index=(host.rankTarget-17+offset)%(host.opponent and 13 or 12)+1
    return targets[index] or "RIVAL "..host.opponent
end
local restrictions = {
    [1002]="grade", [1003]="grade_mirror", [1004]="grade_random",
    [1005]="no_speed", [1006]="no_good", [1007]="no_great",
    [1010]="gauge_lr2", [1011]="gauge_5k", [1012]="gauge_7k",
    [1013]="gauge_9k", [1014]="gauge_24k", [1015]="ln", [1016]="cn", [1017]="hcn"
}
local highlighted, details
function host.highlightCourse()
    local row = not folder(host.current) and host.songs.charts and host.songs.charts[host.current]
    local course = row and row.course
    if highlighted == course then
        if details then host.pollTitles(details) end
        return
    end
    highlighted, details = course, nil
    if not course then host.readCourse(nil); return end
    details = host.readCourse(course, titles) or {}
    for i,slot in ipairs(details) do
        local digest,path = slot[1],slot[2]
        local title = titles[digest] or "----"
        details[i] = (path == "" and "(no song) " or "") .. title
    end
    host.pollTitles(details)
end
host.highlightCourse()

function host.query(f)
    if not live or #parents~=2 then return end
    local source=host.songs.source or host.songs
    if source.hasCourse then return end
    if f.collect then
        for i,row in ipairs(source.charts) do
            f.collect(source[i],row.path,row.digest)
        end
    end
    if f.order then
        local current=host.songs.charts[host.current]
        local view={source=source,charts={}}
        host.current=1
        for i,n in ipairs(f.order) do
            view[i],view.charts[i]=source[n],source.charts[n]
            if view.charts[i]==current then host.current=i end
        end
        host.songs=view
    end
end

local function selectionText(id)
    if id==30 then return host.search or "" end
    if type(id)=="number" and id>=150 and id<=159 then
        return details and details[id-149] or ""
    end
    if id==10 or id==12 then return details and "" or host.songs[host.current] end
    if host.metadata then
        if id==13 then return host.metadata.genre end
        if id==14 then return host.metadata.artist end
        if id==15 then return host.metadata.subartist end
        if id==16 then
            return host.metadata.artist..(host.metadata.subartist~="" and " "..host.metadata.subartist or "")
        end
    end
    if id==1000 then
        local path="Root > "
        for _,parent in ipairs(parents) do path=path..parent[1][parent[2]].." > " end
        return path
    end
    if id==1 then return host.opponent or "" end
    if id==3 then return targetName(0) end
    if type(id)=="number" and id>=200 and id<=219 then
        return targetName(id-(id<210 and 210 or 209))
    end
    return ""
end

local chosen, flags = {}, {}
host.panel = 0
local function option(id)
    if id >= 21 and id <= 23 then return id == host.panel + 20 end
    if host.scene==5 then
        if id==3 then return details~=nil end
        if id==2 and details then return false end
        if restrictions[id] then return details and details[restrictions[id]] or false end
    end
    if flags[id]~=nil then return flags[id] end
    if chosen[id] then return true end
    return (id == 1 and folder(host.current)) or (id == 2 and not folder(host.current))
end

host.chosen, host.descend, host.flags = chosen, descend, flags
host.folder, host.live = folder, live
host.option, host.parents, host.position = option, parents, position
host.selectionText, host.targetName = selectionText, targetName
