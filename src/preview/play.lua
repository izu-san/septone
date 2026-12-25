local host = ...
local bestBp, bestCombo, bestEx = host.bestBp, host.bestCombo, host.bestEx
local bp, copy, deciding = host.bp, host.copy, host.deciding
local digits, entry, ex = host.digits, host.entry, host.ex
local flags, header, imageCell = host.flags, host.header, host.imageCell
local imagePath, images, index = host.imagePath, host.images, host.index
local invoke, label, layout = host.invoke, host.label, host.layout
local observe, offset, paint = host.observe, host.offset, host.paint
local playing, randomDecoration, refs = host.playing, host.randomDecoration, host.refs
local report, result, selectionText = host.report, host.result, host.selectionText
local selectors, settings, shifts = host.selectors, host.settings, host.shifts
local skin, sliders, sources = host.skin, host.sliders, host.sources
local targetName, texts, tick = host.targetName, host.texts, host.tick
local values, visible, widget = host.values, host.visible, host.widget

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
        if src.type==6 then
            part.kind="slider"
            part.sliderRange,part.sliderPosition=src.range or 0,rate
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
        lanesByIndex[i].kind="lane"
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
                    part.kind="laneCell"
                    part.h=notes.size and notes.size[i] or 18
                    paint(part)
                elseif id then report("Missing lane sprite "..tostring(id)) end
            end
        end
    end
end

local nextPulse,pulse=0,0
local function gauge(item,f)
    local ms=host.clock//1000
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
    host.metadata=f.chart
    host.panel=f.adjusting and 1 or 0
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
    for i=0,4 do flags[180+i]=host.metadata and host.metadata.rank==i or false end
    if result then for i=1,7 do host.indices[449+i]=f.layout[i] end end

    host.indices[40]=f.gaugeType
    local rank=math.max(0,8-score*9//maximum)
    for i=0,8 do flags[300+i]=rank==i end
    for i=0,7 do flags[200+i]=current>0 and math.max(0,math.min(7,8-score*9//math.max(1,current)))==i end
    for i=0,5 do flags[150+i]=(host.metadata and host.metadata.chartDifficulty or 0)==i end
    for _,id in ipairs({90,91,92,368,1163,1164}) do refs[id]=host.metadata and host.metadata[id] end
    refs[96],refs[160]=host.metadata and host.metadata.level or 0,f.bpm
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
    refs[420],refs[423],refs[424]=f.counts[6],f.liveEarly,f.liveLate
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
        host.indices[370],host.indices[371]=refs[370],refs[371]
        flags[330]=not f.unsaved and score>math.max(0,bestEx)
        flags[332]=not f.unsaved and (bestBp<0 or bp<bestBp)
        flags[335]=flags[330] and score*9//maximum>math.max(0,bestEx)*9//maximum
    else
        flags[1242],flags[1243]=f.grade>0 and f.fast,f.grade>0 and not f.fast
        host.timers[140]=f.playing and f.rhythm or nil
        host.timers[143]=f.ended>=0 and f.ended or nil
        host.timers[44]=f.maximum>0 and f.maximum-1 or nil
        host.timers[48]=f.fullCombo>0 and f.fullCombo-1 or nil
        host.timers[46]=f.judgment>=0 and f.judgment or nil
        for i=1,8 do
            local k=i%8
            host.timers[70+k]=f.holds[i]>0 and f.holds[i]-1 or nil
            host.timers[50+k]=f.bombs[i]>0 and f.bombs[i]-1 or nil
            host.timers[100+k]=f.presses[i]>f.releases[i] and f.presses[i]-1 or nil
            host.timers[120+k]=f.releases[i]>f.presses[i] and f.releases[i]-1 or nil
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
        host.timers[1]=f.inputStart>=0 and f.inputStart or nil
        host.metadata=f.chart
        local difficulty=host.metadata and host.metadata.chartDifficulty or 0
        for i=0,5 do
            flags[150+i]=difficulty==i
            refs[44+i]=host.metadata and difficulty==i and host.metadata.level or 0
        end
        flags[191]=host.metadata and host.metadata.stage or false
        flags[190]=not flags[191]
        host.hits={}
    else host.timers[1]=host.clock>input and input or nil end
    host.timers[2]=not f.failed and f.fade>=0 and f.fade or nil
    host.timers[3]=f.failed and f.fade>=0 and f.fade or nil
    host.timers[40]=f.ready>=0 and f.ready or nil
    host.timers[41]=f.playing and f.play or nil
    if result then
        host.timers[150],host.timers[151]=0,0
        if (skin.ranktime or 0)==0 then host.timers[152]=0 end
    end
    shifts[1]=offset(nil)
    local now=host.clock//1000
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
            if item.ref and host.metadata then
                if item.ref==10 then text=host.metadata.title
                elseif item.ref==11 then text=host.metadata.subtitle
                elseif item.ref==12 then
                    text=host.metadata.title..(host.metadata.subtitle~="" and " "..host.metadata.subtitle or "")
                elseif item.ref==1003 then text=host.metadata.tableLabel
                elseif item.ref>=13 and item.ref<=16 then text=selectionText(item.ref) end
            end
            if (item.ref==1 and not deciding) or item.ref==3 then text=host.opponent or targetName(0) end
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
                    command.id,command.kind="@notes","notes"
                    paint(command)
                elseif judges[item.key] then feedback(judges[item.key],f)
                elseif timings[item.key] then
                    local part=copy(item)
                    part.id,part.kind="@timing","timing"
                    part.graphColors=timings[item.key].graphColor or "00ff00"
                    paint(part)
                elseif distributions[item.key] then
                    local g=distributions[item.key]
                    local part=copy(item)
                    part.id,part.kind="@distribution","distribution"
                    part.distributionType=g.type or 0
                    part.delayMs,part.reverse=g.delay or 500,g.orderReverse or 0
                    paint(part)
                elseif graphs[item.key] then
                    local graph=graphs[item.key]
                    local part=copy(item)
                    part.id,part.kind="@gaugegraph","gaugeGraph"
                    part.graphColors=table.concat(graph.color or {},",")
                    paint(part)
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
    return {width=tonumber(skin.w), height=tonumber(skin.h), title=entry,
            input=ms("input"), scene=ms("scene"), fade=ms("fadeout"),
            load=ms("loadstart")+ms("loadend"), play=ms("playstart"),
            close=ms("close"), margin=ms("finishmargin")}
end
