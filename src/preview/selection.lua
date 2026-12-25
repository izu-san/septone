local host = ...
local cell, copy = host.cell, host.copy
local cycleIndex, descend, digits = host.cycleIndex, host.descend, host.digits
local dispatch, elapsed = host.dispatch, host.elapsed
local events, flags, folder = host.events, host.flags, host.folder
local grid, imagePath, images = host.grid, host.imagePath, host.images
local index, invoke, label = host.index, host.invoke, host.label
local layout, live, observe = host.layout, host.live, host.observe
local paint, parents, position = host.paint, host.parents, host.position
local refs, regular, report = host.refs, host.regular, host.report
local selectionText, selectors, sets = host.selectionText, host.selectors, host.sets
local settings, skin, sliders = host.settings, host.skin, host.sliders
local snapshot, sources, texts = host.snapshot, host.sources, host.texts
local tick, values, visible = host.tick, host.values, host.visible
local widget = host.widget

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

local selection = {}
function selection.selectable()
    return not folder(host.current) and not (live and host.songs.charts[host.current].course)
end

function selection.target(f)
    local goal=host.rankTarget==29 and f.target or nil
    refs[121],refs[151]=goal,goal
    refs[153]=goal and f.comparison>=0 and f.comparison-goal or nil
end

function selection.metadata(f)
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
    refs[72]=refs[74] and 2*refs[74] or nil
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

assert(skin.type == 5 and skin.w > 0 and skin.h > 0, "invalid selection canvas")
local list = assert(skin.songlist, "missing song list")
local center = assert(math.tointeger(list.center), "invalid song list center") + 1
assert(list.liston[center] and list.listoff[center], "missing center row")

local graphs={}
for _,g in ipairs(skin.judgegraph or {}) do
    if g.type==0 then graphs[g.id]="density" end
end
for _,g in ipairs(skin.bpmgraph or {}) do graphs[g.id]="tempo" end
local meters={}
for _,g in ipairs(skin.graph or {}) do
    if g.type==17 or g.type==18 or g.type==19 then
        meters[g.id]=g.type
        images[g.id]=g
    end
end
for id,slider in pairs(sliders) do
    if slider.type==1 then
        images[id]=slider
    elseif not images[id] and (slider.type==17 or slider.type==18 or slider.type==19) then
        images[id]={id=id,src=slider.src,x=slider.x,y=slider.y,w=slider.w,h=slider.h,
                    divx=slider.divx,divy=slider.divy}
    end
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
            item.kind = graphs[d.id]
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
local delayedButton={[12]=true,[13]=true,[400]=true,[15]=true,[16]=true,[19]=true,[316]=true,[317]=true,[318]=true}
local inputDelay=tonumber(host.header.input or skin.input) or 0
local direct={}
for _,id in ipairs{14,40,42,55,59,72,74,75,77,78,79,301,302,303,304,305,306,307,330,331,341} do direct[id]=true end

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
        local n = (host.current - 1 + i - center) % #host.songs + 1
        local indexed=host.songs.ordinals and f.catalog[host.songs.ordinals[n]]
        local kind=1
        if folder(n) then kind=container(f,n) and 6 or snapshot=="" and 2 or 3
        elseif live and host.songs.charts[n].course then
            kind=host.songs.charts[n].missing and 5 or 4
        elseif indexed and indexed.missing then kind=5
        elseif live and (not host.songs.charts[n].path or (n==host.current and f.missing)) then kind=5 end
        local neighbor=live and kind==1 and n~=host.current and host.songs.charts[n]
        local summary=neighbor and f.bars[neighbor.path]
        if summary and summary.digest~=neighbor.digest then summary=nil end
        if summary and not summary.available then kind=5 end
        local item = row and row[kind]
        local style = indexed and indexed.fresh and freshLabel or labels[kind]
        if item and visible(item) then
            bars[i-1]=item
            paint(item, n == host.current and display or host.songs[n], i == center, style)
            if kind==3 then drawDistribution(item,distribution(f,n)) end
            if neighbor and neighbor.digest then
                local chart=neighbor
                if not f.seen[chart.path] and #f.requests<128 then
                    f.seen[chart.path]=true
                    table.insert(f.requests,chart.path)
                    table.insert(f.requests,chart.digest)
                end
            end
            local lampIndex=kind==1 and (n==host.current and f.lamp or indexed and indexed.lamp or summary and summary.lamp) or 0
            local lamp=lamps[lampIndex+1]
            if lamp and visible(lamp) then
                local part=copy(lamp)
                part.x,part.y=item.x+lamp.x,item.y+lamp.y
                lights[#lights+1]=part
            end
            local data=kind==1 and (n==host.current and f.chart or indexed or summary)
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
        host.timers,host.panel={[11]=0},0
        for _,event in pairs(events) do event.last=nil end
    end
    settings(f,selection)
    local pending
    local now,activePanel=host.clock,f.panel
    local searchable=live and #parents==2 and not host.songs.hasCourse
    if action=="click" then
        local handled=false
        for i=#host.hits,1,-1 do
            local item,target=host.hits[i].item,host.hits[i].target
            if x>=item.x and x<=item.x+item.w and y>=item.y and y<=item.y+item.h then
                handled=true
                local click=target.click or 0
                if click==1 then direction=-direction
                elseif click==2 then direction=x>=item.x+item.w/2 and 1 or -1
                elseif click==3 then direction=y>=item.y+item.h/2 and 1 or -1 end
                -- Only a direct click binding can change stored client options.
                if target.level then
                    if direction>0 and (inputDelay<=0 or now/1000>inputDelay) then
                        pending=10000+target.level
                    end
                elseif target.search then
                    if direction>0 and (inputDelay<=0 or now/1000>inputDelay) then pending=30 end
                elseif target.act==12 and not searchable then
                    -- No chart ordering on folders or courses.
                elseif delayedButton[target.act] then
                    if inputDelay<=0 or now/1000>inputDelay then pending=target.act*direction end
                elseif direct[target.act] then pending=target.act*direction
                else invoke(dispatch,target.act,direction) end
                break
            end
        end
        if not handled and host.panel==0 then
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
    host.hits,bars={},{}
    f.requests,f.seen={},{}
    if host.panel ~= activePanel then
        if host.panel>0 then host.timers[20+host.panel],host.timers[30+host.panel]=nil,now end
        if activePanel>0 then host.timers[20+activePanel],host.timers[30+activePanel]=now,nil end
        host.panel=activePanel
    end
    local previous, index = host.songs,host.current
    local selected, prefix = nil, ""
    host.query(f)
    if snapshot ~= "" and action == "open" and folder(host.current) then
        descend()
    elseif live and action == "open" then
        local chart = host.songs.charts[host.current]
        if chart.course then
            selected = chart
        elseif chart.path and regular(chart.path) then
            selected = chart
        elseif chart.path then
            prefix = "[Missing] "
        end
    elseif action == "back" and #parents > 0 then
        host.songs, host.current = table.unpack(table.remove(parents))
    end
    host.current = (host.current - 1 + step) % #host.songs + 1
    host.highlightCourse()
    local row = live and not folder(host.current) and host.songs.charts[host.current] or nil
    local path = row and row.path
    local available=path and regular(path) and path
    f.missing=row and not available and (not row.course or row.missing)
    local changed=previous~=host.songs or index~=host.current
    if changed or (row and not available) then
        if changed then host.timers[11]=now end
        f.lamp,f.best,f.minimum,f.plays,f.clears=0,-1,-1,0,0
        f.recordCombo,f.early,f.late=-1,-1,-1
        f.chart=nil
        settings(f,selection)
    end
    if folder(host.current) then
        local stats=distribution(f,host.current)
        refs[300]=stats and stats.count or 0
    end
    refs[57],refs[58],refs[59]=f.masterLevel,f.keyLevel,f.musicLevel
    host.indices[12],host.search=f.sort or 0,f.search
    tick()
    if row and not row.path and f.missing then prefix="[Missing] " end
    local display = host.songs[host.current]
    -- Legacy definitions omit the list destination. Insert their rows
    -- beneath the active panel without reordering any declared layers.
    local function hovered(item)
        local rect=item.hover
        if not rect then return true end
        if not f.mouseX or type(rect)~="table" then return false end
        local x,y=f.mouseX-item.x-(rect.x or 0),f.mouseY-item.y-(rect.y or 0)
        return x>=0 and x<(rect.w or 0) and y>=0 and y<(rect.h or 0)
    end
    if live and not folder(host.current) and not f.chart and host.songs.loaded then
        host.songs.loaded[host.current]=nil
    end
    if not folder(host.current) and f.chart and elapsed(11,1000)>350 then
        host.songs.loaded=host.songs.loaded or {}
        host.songs.loaded[host.current]=true
    end
    local implicit=not has_list
    for _, item in ipairs(elements) do
        -- SkinNumber prepares the value before its own draw predicate.
        -- Earlier destinations still see the preceding frame's callback state.
        local v=values[item.key]
        if v and type(v.value)=="function" then v.sample=invoke(v.value) end
        item.observe=f.observe
        if visible(item,true) and hovered(item) then
            if live and #parents==2 and not host.songs.hasCourse and host.panel==0 and
               item.rect.a>0 and
               (item.ref==30 or item.id=="default_search_window") then
                local hit=item
                if item.id=="default_search_window" then
                    hit={x=item.x+18,y=item.y+19,w=350,h=50}
                elseif item.id=="default_search_search" then
                    hit={x=item.x,y=item.y,w=math.min(item.w,272),h=item.h}
                end
                host.hits[#host.hits+1]={item=hit,target={search=true}}
            end
            local slider=sliders[item.key]
            local meter=meters[item.key]
            if meter then
                item=copy(item)
                item.w=item.w*refs[meter+40]/100
            elseif slider and (slider.type==17 or slider.type==18 or slider.type==19)
                and type(slider.range)=="number" and slider.range>0 and slider.range<=100000
                and (slider.angle==1 or slider.angle==2 or slider.angle==0 or slider.angle==3) then
                item=copy(item)
                local sign=(slider.angle==2 or slider.angle==3) and -1 or 1
                item.levelRange=sign*slider.range
                item.levelAxis=(slider.angle==1 or slider.angle==3) and "x" or "y"
                item.levelId=slider.type
                item[item.levelAxis]=item[item.levelAxis]+item.levelRange*refs[slider.type+40]/100
            elseif slider and slider.type==1 and slider.angle==2 then
                item.kind=item.kind or "slider"
                item.sliderRange,item.sliderPosition=slider.range,(host.current-1)/#host.songs
            end
            if implicit and host.panel>0 and item.timer==host.panel+20 then
                paintRows(display,f)
                implicit=false
            end
            if item.rows then
                if item.observe then observe(item) end
                if item.rect.a>0 then paintRows(display,f) end
            elseif graphs[item.key] then
                if item.observe then observe(item) end
                if item.rect.a>0 and f.chart and host.songs.loaded and host.songs.loaded[host.current] then paint(item)
                elseif item.rect.a>0 and item.kind=="density" then
                    local empty=copy(item)
                    empty.kind="emptyDensity"
                    paint(empty)
                end
            elseif item.key==-100 then
                if flags[191] then widget(item) end
            else
                local value=selectionText(item.ref)
                if item.localSelector and not item.ref and texts[item.key] and type(texts[item.key].constantText)=="string" then
                    value=texts[item.key].constantText
                end
                local unavailable=f.retained and folder(host.current) and (item.title or item.ref==1000)
                if not unavailable and (not item.ref or value~="") then widget(item,value)
                elseif item.ref==30 and item.observe then observe(item,value) end
            end
        end
    end
    if implicit then paintRows(display,f) end
    return {width=skin.w, height=skin.h, title=prefix .. display, cursor=position(),
            selectedPath=selected and selected.path, selectedDigest=selected and selected.digest,
            rowPath=available or nil, rowDigest=row and row.digest, directory=folder(host.current),
            event=math.tointeger(pending or 0), neighbors=f.requests,
            ordinal=host.songs.ordinals and host.songs.ordinals[host.current],
            depth=#parents, course=selected and selected.course}
end
